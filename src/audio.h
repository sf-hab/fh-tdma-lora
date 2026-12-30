#pragma once
#include <Arduino.h>

// Audio front end (Heltec V3, XIAO voice build): INMP441 or SPH0645 I2S mic in, MAX98357A I2S amp out
// (or sigma-delta on PIN_AUDIO_OUT into an RC low-pass), PTT switch. 8 kHz, 16-bit PCM.
// This is the capture/playback layer for Codec2 voice; the radio does not
// carry audio yet. Test modes check the hardware on the bench.
namespace audio {

// Mic types (`audio mictype`, saved). The INMP441 bus runs at 8 kHz; the SPH0645
// needs a faster clock, so its bus runs at 32 kHz with 4:1 conversion for Codec2.
static const uint8_t MIC_INMP441 = 0;
static const uint8_t MIC_SPH0645 = 1;

// Codec: while PTT is held, mic -> Codec2 encode -> decode -> speaker, no radio.
enum class Loop : uint8_t { Off, On, Ptt, Codec };

void begin();
void loop();                 // PTT debounce and meter output (main loop)

bool available();            // false on boards without audio pins
bool pttDown();              // debounced PTT state

void setLoopback(Loop mode); // mic -> speaker: off, always, or only while PTT is held
void setTone(bool on);       // 1 kHz test tone to the speaker
void setMeter(bool on);      // print mic level twice a second
bool setMicRight(bool right);// swap I2S channel if the mic reads silence
void setMicGainDb(int db);
void setMicType(uint8_t type);   // MIC_INMP441 or MIC_SPH0645; the audio task restarts I2S
void setSdDelayMode(int mode);   // SD input delay 0, 1 or 2; -1 = auto (SPH0645: tries each)
const char* micTypeName(uint8_t type);   // mic gain before the meter, loopback and Codec2, -10..+30 dB
bool codecLoop();            // Loop::Codec selected
void setGainDb(int db);      // output gain for tone and loopback, -40..+30 dB

void printStatus(Print& out);

}  // namespace audio
