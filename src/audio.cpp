#include "audio.h"
#include "terminal.h"
#include "config.h"
#include "settings.h"
#include "voice.h"

#if HAS_AUDIO
#include <driver/i2s.h>
#if defined(BOARD_HELTEC_V3)
#include <soc/soc.h>
#include <soc/usb_serial_jtag_reg.h>
#endif
#include <math.h>
#include "resample.h"
#if CONFIG_IDF_TARGET_ESP32S3
#include <soc/i2s_struct.h>
#endif

namespace audio {

static const int RATE = 8000;              // Codec2 rate; the INMP441 bus runs at this rate
static const int BUS_RATE_SPH = 32000;     // SPH0645 bus: 2.048 MHz bit clock (it sleeps below ~1 MHz)
static const int BLOCK = 160;              // 20 ms at 8 kHz
static const int MAX_FRAMES = 4 * BLOCK;   // 20 ms at 32 kHz
static const int MIC_SHIFT = 14;           // top 18 bits of the 32-bit word (both mics are MSB first)
static const i2s_port_t PORT = I2S_NUM_0;  // mic in, and the MAX98357A out when AUDIO_OUT_I2S
static const uint32_t PTT_DEBOUNCE_MS = 20;

#if !AUDIO_OUT_I2S
// Sigma-delta output: audio task fills a ring, an 8 kHz timer ISR drains it.
static const int SD_CHANNEL = 0;
static const uint16_t RING = 1024;         // 128 ms
static volatile int16_t s_ring[RING];
static volatile uint16_t s_head = 0, s_tail = 0;
static hw_timer_t* s_timer = nullptr;
#endif
static volatile uint32_t s_underruns = 0;

static bool s_ok = false;
static TaskHandle_t s_task = nullptr;
static bool s_started = false;             // begin() ran (skipped in safe mode)
static volatile bool s_micRight = false;
// Mic type and SD input delay asked for (settings / terminal) and in use (audio task).
static volatile uint8_t s_wantType = MIC_INMP441;
static volatile int8_t s_wantDelay = -1;   // -1 = auto
static uint8_t s_type = 0xFF;              // nothing installed yet
static int8_t s_delayReq = -2;
static volatile int8_t s_delay = 0;        // SD delay mode in use (0 bypass, 1/2 one clock edge)
static volatile uint8_t s_align = (uint8_t)resample::Align::NoData;
static volatile bool s_calibrating = false;
static volatile bool s_installed = false;
static volatile float s_dcFs = 0;          // mic DC offset, fraction of full scale (18-bit)
static volatile Loop s_loop = Loop::Off;
static volatile bool s_tone = false;
static volatile int32_t s_gainQ8 = 256;    // output gain, Q8 (256 = 0 dB); set from settings in begin()
static int s_gainDb = 0;
static volatile int32_t s_micQ8 = 1024;    // mic gain, Q8 (1024 = +12 dB)
static int s_micDb = 12;
static bool s_meter = false;
static uint32_t s_meterMs = 0;

// Mic level over the last block (written by the audio task, read by the main loop).
static volatile float s_rmsDb = -120.0f, s_peakDb = -120.0f;
static volatile uint32_t s_blocks = 0, s_micErrors = 0;

// PTT debounce state (main loop only).
static bool s_pttStable = false, s_pttRaw = false;
static uint32_t s_pttChangeMs = 0;
static volatile bool s_pttDown = false;

#if !AUDIO_OUT_I2S
static void onSampleTimer() {
  uint8_t duty = 128;
  if (s_tail != s_head) {
    int16_t s = s_ring[s_tail];
    s_tail = (s_tail + 1) % RING;
    duty = (uint8_t)((s >> 8) + 128);
  } else if (s_loop != Loop::Off || s_tone) {
    s_underruns++;
  }
  sigmaDeltaWrite(SD_CHANNEL, duty);
}

static void pushOut(const int16_t* pcm, int n) {
  for (int i = 0; i < n; i++) {
    uint16_t next = (s_head + 1) % RING;
    if (next == s_tail) return;            // full: drop the rest of this block
    s_ring[s_head] = pcm[i];
    s_head = next;
  }
}
#endif

// Both slots are read (and written), and the mic slot is picked in software, so
// `audio mic left|right` needs no driver restart. With AUDIO_OUT_I2S the same port
// also transmits: the MAX98357A shares the mic's bit clock and word select.
// INMP441: 8 kHz, exactly as before. SPH0645: 32 kHz (its clock must be at least
// 1-2 MHz), with 4:1 conversion to and from 8 kHz in the audio task.
static int busRate(uint8_t type) { return type == MIC_SPH0645 ? BUS_RATE_SPH : RATE; }

// Delay of the SD input inside the S3's I2S receiver, by one module clock edge.
// The SPH0645 changes SD close to the bit clock edge where the ESP32 samples it, so
// without a delay the ESP32 can read each bit one clock early and lose the sign bit.
static void setSdDelay(int mode) {
#if CONFIG_IDF_TARGET_ESP32S3
  I2S0.rx_timing.rx_sd_in_dm = mode & 3;
  I2S0.rx_conf.rx_update = 1;
#endif
  s_delay = (int8_t)mode;
}

static bool i2sInstall(uint8_t type) {
  i2s_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | (AUDIO_OUT_I2S ? I2S_MODE_TX : 0));
  cfg.sample_rate = busRate(type);
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags = 0;
  cfg.dma_buf_count = type == MIC_SPH0645 ? 8 : 4;
  cfg.dma_buf_len = BLOCK;                 // 20 ms of buffers at 8 kHz, 40 ms at 32 kHz
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = true;           // play silence if the task falls behind
  if (i2s_driver_install(PORT, &cfg, 0, nullptr) != ESP_OK) return false;

  i2s_pin_config_t pins;
  memset(&pins, 0, sizeof(pins));
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = PIN_MIC_SCK;
  pins.ws_io_num = PIN_MIC_WS;
  pins.data_out_num = AUDIO_OUT_I2S ? PIN_AUDIO_OUT : I2S_PIN_NO_CHANGE;
  pins.data_in_num = PIN_MIC_SD;
  if (i2s_set_pin(PORT, &pins) != ESP_OK) {
    i2s_driver_uninstall(PORT);
    return false;
  }
  i2s_zero_dma_buffer(PORT);
  setSdDelay(0);
  return true;
}

static inline int16_t sat16(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v; }

// SD delay modes tried by auto, in order, for the SPH0645.
static const int8_t TRY_DELAY[3] = {1, 2, 0};
static const int CAL_SETTLE = 3, CAL_BLOCKS = 8;    // blocks (20 ms) per mode tried

static void audioTask(void*) {
  static int32_t raw[2 * MAX_FRAMES];
  static int16_t pcm[MAX_FRAMES];
  static int16_t out[MAX_FRAMES];
#if AUDIO_OUT_I2S
  static int32_t tx[2 * MAX_FRAMES];
#endif
  static float taps[resample::TAPS];
  static resample::Decim4 dec;
  static resample::Interp4 itp;
  resample::design(taps);
  dec.begin(taps);
  itp.begin(taps);
  int32_t dc = 0;                          // DC estimate, Q8
  uint32_t phase = 0;                      // tone phase, 1/8 cycle steps
  static const int16_t SINE8[8] = {0, 5792, 8191, 5792, 0, -5792, -8191, -5792};  // 1 kHz at 8 kHz, -12 dBFS
  uint32_t orMask = 0;                     // OR of mic words, for the alignment check
  int orBlocks = 0;
  int cal = -1, calBlocks = 0;             // auto SD delay: index into TRY_DELAY, -1 = done
  int8_t calFirstLate = -1;
  for (;;) {
    // Mic type or SD delay changed: restart the driver here, where nothing else uses it.
    if (s_wantType != s_type || s_wantDelay != s_delayReq) {
      bool reinstall = s_wantType != s_type;
      s_type = s_wantType;
      s_delayReq = s_wantDelay;
      if (reinstall) {
        if (s_installed) i2s_driver_uninstall(PORT);
        s_installed = i2sInstall(s_type);
        if (!s_installed) terminal::out().print("Audio: I2S driver failed to start.\r\n");
        dec.reset();
        itp.reset();
        dc = 0;
      }
      if (s_installed) {
        if (s_type == MIC_SPH0645 && s_delayReq < 0) {
          cal = 0;                         // try each delay mode, keep the first that reads 18 clean bits
          calBlocks = 0;
          calFirstLate = -1;
          setSdDelay(TRY_DELAY[0]);
        } else {
          cal = -1;
          setSdDelay(s_delayReq < 0 ? 0 : s_delayReq);
        }
      }
      s_calibrating = cal >= 0;
      orMask = 0;
      orBlocks = 0;
    }
    if (!s_installed) {
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    const bool sph = s_type == MIC_SPH0645;
    const int frames = sph ? MAX_FRAMES : BLOCK;
    size_t got = 0;
    if (i2s_read(PORT, raw, frames * 2 * sizeof(int32_t), &got, pdMS_TO_TICKS(100)) != ESP_OK || got == 0) {
      s_micErrors++;
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    int nb = got / (2 * sizeof(int32_t));  // stereo frames on the bus
    int slot = s_micRight ? 1 : 0;

    // Where the data sits in the word (see resample::alignOf), checked about once a second.
    uint32_t blockOr = 0;
    for (int i = 0; i < nb; i++) blockOr |= (uint32_t)raw[2 * i + slot];
    if (cal >= 0) {
      if (++calBlocks > CAL_SETTLE) orMask |= blockOr;
      if (calBlocks >= CAL_SETTLE + CAL_BLOCKS) {
        resample::Align a = resample::alignOf(orMask);
        s_align = (uint8_t)a;
        if (a == resample::Align::Late && calFirstLate < 0) calFirstLate = TRY_DELAY[cal];
        if (a == resample::Align::Ok || a == resample::Align::Wide || ++cal >= 3) {
          // Nothing read clean: a mode that reads one bit late still works (shifted back below).
          bool clean = a == resample::Align::Ok || a == resample::Align::Wide;
          int pick = clean ? s_delay : calFirstLate >= 0 ? calFirstLate : TRY_DELAY[0];
          if (!clean && calFirstLate >= 0) s_align = (uint8_t)resample::Align::Late;
          cal = -1;
          setSdDelay(pick);
          s_calibrating = false;
        } else {
          setSdDelay(TRY_DELAY[cal]);
        }
        calBlocks = 0;
        orMask = 0;
        orBlocks = 0;
      }
    } else {
      orMask |= blockOr;
      if (++orBlocks >= 50) {
        s_align = (uint8_t)resample::alignOf(orMask);
        orMask = 0;
        orBlocks = 0;
      }
    }
    const bool late = sph && s_align == (uint8_t)resample::Align::Late;

    // Mic words -> 8 kHz samples (18-bit range) in pcm[] before DC removal and gain.
    static int32_t mic[BLOCK * 2];
    int n = 0;
    if (sph) {
      for (int i = 0; i < nb && n < (int)(sizeof(mic) / sizeof(mic[0])); i++) {
        int32_t w = raw[2 * i + slot];
        if (late) w = (int32_t)((uint32_t)w << 1);  // bit 31 held the previous slot's last bit
        float o;
        if (dec.push((float)(w >> MIC_SHIFT), &o)) mic[n++] = (int32_t)lrintf(o);
      }
    } else {
      for (int i = 0; i < nb; i++) mic[n++] = raw[2 * i + slot] >> MIC_SHIFT;
    }

    double sumSq = 0;
    int peak = 0;
    for (int i = 0; i < n; i++) {
      int32_t v = mic[i];
      dc += ((v << 8) - dc) >> 9;          // slow high-pass, ~2.5 Hz corner
      v -= dc >> 8;
      pcm[i] = sat16((v * s_micQ8) >> 8);
      sumSq += (double)pcm[i] * pcm[i];
      int a = pcm[i] < 0 ? -pcm[i] : pcm[i];
      if (a > peak) peak = a;
    }
    s_dcFs = (dc / 256.0f) / 131072.0f;
    s_rmsDb = n ? 10.0f * log10f((float)(sumSq / n) / (32768.0f * 32768.0f) + 1e-12f) : -120.0f;
    s_peakDb = 20.0f * log10f(peak / 32768.0f + 1e-6f);
    s_blocks++;

    voice::onMicBlock(pcm, n);

    bool play = true;
    int32_t g = s_gainQ8;
    if (s_tone) {
      for (int i = 0; i < n; i++) out[i] = sat16((SINE8[(phase++) & 7] * g) >> 8);
    } else if (voice::playBlock(out, n)) {
      for (int i = 0; i < n; i++) out[i] = sat16((out[i] * g) >> 8);
    } else {
      Loop m = s_loop;
      if (m == Loop::On || (m == Loop::Ptt && s_pttDown)) {
        for (int i = 0; i < n; i++) out[i] = sat16((pcm[i] * g) >> 8);
      } else {
        play = false;
        memset(out, 0, n * sizeof(out[0]));
      }
    }
#if AUDIO_OUT_I2S
    // Same sample in both slots, so the amp plays it in any SD_MODE (left, right or mix).
    // The amp shares the mic's clocks, so at 32 kHz each 8 kHz sample becomes four.
    int nt = 0;
    if (sph) {
      for (int i = 0; i < n; i++) {
        float y[4];
        itp.push((float)out[i], y);
        for (int p = 0; p < 4; p++, nt++) tx[2 * nt] = tx[2 * nt + 1] = (int32_t)sat16((int32_t)lrintf(y[p])) << 16;
      }
    } else {
      for (int i = 0; i < n; i++, nt++) tx[2 * nt] = tx[2 * nt + 1] = (int32_t)out[i] << 16;
    }
    size_t wrote = 0;
    i2s_write(PORT, tx, nt * 2 * sizeof(int32_t), &wrote, pdMS_TO_TICKS(50));
    if (play && wrote < (size_t)nt * 2 * sizeof(int32_t)) s_underruns++;
#else
    if (play) pushOut(out, n);
#endif
  }
}

void begin() {
#if defined(BOARD_HELTEC_V3)
  // GPIO19/20 are the S3's native USB pins. The Heltec V3 talks USB through its
  // CP2102 instead, but the USB PHY still owns these pads after boot, which can
  // hide a button press from the GPIO input. Hand the pads back to the GPIO matrix.
  if (PIN_PTT == 19 || PIN_PTT == 20) CLEAR_PERI_REG_MASK(USB_SERIAL_JTAG_CONF0_REG, USB_SERIAL_JTAG_USB_PAD_ENABLE);
#endif
  pinMode(PIN_PTT, INPUT_PULLUP);
  s_started = true;
  s_pttRaw = s_pttStable = (digitalRead(PIN_PTT) == LOW);
  s_pttDown = s_pttStable;
  s_pttChangeMs = millis();
  setGainDb(g_settings.audioGainDb);
  setMicGainDb(g_settings.micGainDb);

#if !AUDIO_OUT_I2S
  sigmaDeltaSetup(PIN_AUDIO_OUT, SD_CHANNEL, 312500);
  sigmaDeltaWrite(SD_CHANNEL, 128);        // mid-scale = silence
#endif
  s_wantType = g_settings.micType == MIC_SPH0645 ? MIC_SPH0645 : MIC_INMP441;
  s_wantDelay = g_settings.micSdDelay;
  s_type = s_wantType;
  s_delayReq = -2;                         // the audio task applies the delay (and auto) on its first pass
  s_installed = i2sInstall(s_type);
  if (!s_installed) {
    Serial.print("Audio: I2S driver failed to start.\r\n");
    return;
  }
#if !AUDIO_OUT_I2S
  // 8 kHz sample clock: 80 MHz APB / 80 = 1 MHz tick, alarm every 125 ticks.
  s_timer = timerBegin(1, 80, true);
  timerAttachInterrupt(s_timer, &onSampleTimer, true);
  timerAlarmWrite(s_timer, 1000000 / RATE, true);
  timerAlarmEnable(s_timer);
#endif

  // Core 1 with the main loop; the radio task owns core 0.
  // Codec2 keeps big arrays on the stack: about 23 KB to encode (analyse_one_frame ->
  // nlp) and 25 KB to decode with the post filter (measured with -fstack-usage).
  // 64 KB leaves plenty of margin; the S3 has the RAM.
  xTaskCreatePinnedToCore(audioTask, "audio", 65536, nullptr, 2, &s_task, 1);
  s_ok = true;
}

void loop() {
  if (!s_started) return;
  bool raw = (digitalRead(PIN_PTT) == LOW);
  uint32_t now = millis();
  if (raw != s_pttRaw) {
    s_pttRaw = raw;
    s_pttChangeMs = now;
  } else if (raw != s_pttStable && now - s_pttChangeMs >= PTT_DEBOUNCE_MS) {
    s_pttStable = raw;
    s_pttDown = raw;
    terminal::out().print(raw ? "[PTT down]\r\n" : "[PTT up]\r\n");
  }
  if (s_meter && s_ok && now - s_meterMs >= 500) {
    s_meterMs = now;
    float r = s_rmsDb;
    int bars = (int)((r + 90.0f) / 3.0f);  // -90 dBFS .. 0 dBFS -> 0..30
    if (bars < 0) bars = 0;
    if (bars > 30) bars = 30;
    char bar[31];
    memset(bar, '#', bars);
    bar[bars] = 0;
    terminal::out().printf("mic %6.1f dBFS rms %6.1f peak %s%s\r\n", r, (float)s_peakDb, s_pttDown ? "PTT " : "", bar);
  }
}

bool available() { return s_ok; }
bool pttDown() { return s_pttDown; }
void setLoopback(Loop mode) { s_loop = mode; }
void setTone(bool on) { s_tone = on; }
void setMeter(bool on) { s_meter = on; s_meterMs = 0; }
bool setMicRight(bool right) {
  s_micRight = right;
  return s_ok;
}
void setMicType(uint8_t type) { s_wantType = type == MIC_SPH0645 ? MIC_SPH0645 : MIC_INMP441; }
void setSdDelayMode(int mode) { s_wantDelay = (int8_t)(mode < 0 || mode > 2 ? -1 : mode); }
const char* micTypeName(uint8_t type) { return type == MIC_SPH0645 ? "SPH0645" : "INMP441"; }
void setMicGainDb(int db) {
  s_micDb = db;
  s_micQ8 = (int32_t)(256.0f * powf(10.0f, db / 20.0f) + 0.5f);
}
bool codecLoop() { return s_loop == Loop::Codec; }
void setGainDb(int db) {
  s_gainDb = db;
  s_gainQ8 = (int32_t)(256.0f * powf(10.0f, db / 20.0f) + 0.5f);
}

void printStatus(Print& out) {
  static const char* loopName[] = {"off", "on", "ptt", "codec"};
  out.printf("Audio:     mic %s %s (SCK %d, WS %d, SD %d, %s channel), PTT GPIO%d %s\r\n",
             micTypeName(s_wantType), s_ok && s_installed ? "running" : "FAILED", PIN_MIC_SCK, PIN_MIC_WS, PIN_MIC_SD,
             s_micRight ? "right" : "left", PIN_PTT, s_pttDown ? "DOWN" : "up");
  int rate = busRate(s_wantType);
  out.printf("           I2S %d kHz, bit clock %.3f MHz; SD delay %d (%s)%s; mic data %s; DC offset %+.2f%% of full scale\r\n",
             rate / 1000, rate * 64 / 1e6, (int)s_delay, s_wantDelay < 0 ? "auto" : "set",
             s_calibrating ? ", still testing" : "", resample::alignName((resample::Align)s_align), s_dcFs * 100.0f);
#if AUDIO_OUT_I2S
  out.printf("           out: MAX98357A, BCLK GPIO%d, LRC GPIO%d, DIN GPIO%d\r\n", PIN_MIC_SCK, PIN_MIC_WS, PIN_AUDIO_OUT);
#else
  out.printf("           out: sigma-delta on GPIO%d (RC low-pass)\r\n", PIN_AUDIO_OUT);
#endif
  out.printf("           mic gain %+d dB (aim for speech peaks around -12 dBFS)\r\n", s_micDb);
  out.printf("           level %.1f dBFS rms, %.1f peak; loop %s, gain %d dB, tone %s; blocks %lu, read errors %lu, underruns %lu\r\n",
             (float)s_rmsDb, (float)s_peakDb, loopName[(int)s_loop], s_gainDb, s_tone ? "on" : "off",
             (unsigned long)s_blocks, (unsigned long)s_micErrors, (unsigned long)s_underruns);
  if (s_task) out.printf("           audio task stack: %u of 65536 bytes never used\r\n",
                         (unsigned)uxTaskGetStackHighWaterMark(s_task));
}

}  // namespace audio

#else  // no audio on this board

namespace audio {
void begin() {}
void loop() {}
bool available() { return false; }
bool pttDown() { return false; }
void setLoopback(Loop) {}
void setTone(bool) {}
void setMeter(bool) {}
bool setMicRight(bool) { return false; }
void setMicType(uint8_t) {}
void setSdDelayMode(int) {}
const char* micTypeName(uint8_t type) { return type == MIC_SPH0645 ? "SPH0645" : "INMP441"; }
void setGainDb(int) {}
void setMicGainDb(int) {}
bool codecLoop() { return false; }
void printStatus(Print& out) { out.print("Audio:     not available on this board\r\n"); }
}  // namespace audio

#endif
