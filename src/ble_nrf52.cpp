// Bluetooth LE terminal on the nRF52840 (RAK boards): the same Nordic UART
// Service as ble.cpp (NimBLE, ESP32), here through Adafruit's Bluefruit library
// on Nordic's SoftDevice. The phone page connects to both the same way.
// No firmware update service: updating over Bluetooth is ESP32 only so far.
#include "plat.h"
#ifdef ARDUINO_ARCH_NRF52
#include "bleterm.h"
#include "settings.h"
#include <bluefruit.h>
#include <stream_buffer.h>
#include <semphr.h>

namespace ble {

static const size_t TX_BUF = 8192;  // a full `help` listing fits
static const size_t RX_BUF = 512;

static BLEUart s_uart(RX_BUF);
static bool s_running = false;
static volatile bool s_flush = false;
static StreamBufferHandle_t s_txBuf = nullptr;
static SemaphoreHandle_t s_txLock = nullptr;
static uint8_t s_pend[244];
static size_t s_pendLen = 0;
static uint32_t s_dropped = 0, s_connects = 0;
static char s_name[16];

static void onConnect(uint16_t conn) {
  s_connects++;
  BLEConnection* c = Bluefruit.Connection(conn);
  if (c) {
    c->requestMtuExchange(247);
    c->requestConnectionParameter(12);  // 15 ms: terminal output keeps up
  }
}

static void onDisconnect(uint16_t, uint8_t) { s_flush = true; }

void begin() {
  if (!g_settings.ble || s_running) return;
  s_txBuf = xStreamBufferCreate(TX_BUF, 1);
  s_txLock = xSemaphoreCreateMutex();
  if (!s_txBuf || !s_txLock) return;
  snprintf(s_name, sizeof(s_name), "FH-%s", g_settings.name[0] ? g_settings.name : "node");
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);  // MTU 247
  if (!Bluefruit.begin(1, 0)) return;
  plat::onSoftDeviceEnabled();  // keep the 32 MHz crystal on for the slot clock
  Bluefruit.autoConnLed(false);
  Bluefruit.setTxPower(0);
  Bluefruit.setName(s_name);
  Bluefruit.Periph.setConnectCallback(onConnect);
  Bluefruit.Periph.setDisconnectCallback(onDisconnect);
  s_uart.begin();
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addService(s_uart);  // service in the advertisement, name in the scan response
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(160, 800);  // 100-500 ms
  Bluefruit.Advertising.setFastTimeout(30);
  s_running = Bluefruit.Advertising.start(0);
}

bool running() { return s_running; }
bool connected() { return s_running && Bluefruit.connected() && s_uart.notifyEnabled(); }

void write(const uint8_t* data, size_t len) {
  if (!connected() || !len) return;
  if (xSemaphoreTake(s_txLock, pdMS_TO_TICKS(5)) != pdTRUE) {
    s_dropped += len;
    return;
  }
  size_t room = xStreamBufferSpacesAvailable(s_txBuf);
  if (room < len) s_dropped += len - room;  // never block the main loop for the phone
  if (room) xStreamBufferSend(s_txBuf, data, len < room ? len : room, 0);
  xSemaphoreGive(s_txLock);
}

int available() { return s_running ? s_uart.available() : 0; }
int read() { return s_running ? s_uart.read() : -1; }

void loop() {
  if (!s_running) return;
  if (s_flush) {
    s_flush = false;
    if (xSemaphoreTake(s_txLock, pdMS_TO_TICKS(5)) == pdTRUE) {
      xStreamBufferReset(s_txBuf);
      s_pendLen = 0;
      xSemaphoreGive(s_txLock);
    }
  }
  if (!connected()) return;
  BLEConnection* c = Bluefruit.Connection(Bluefruit.connHandle());
  size_t chunk = c && c->getMtu() > 3 ? c->getMtu() - 3 : 20;
  if (chunk > sizeof(s_pend)) chunk = sizeof(s_pend);
  for (int i = 0; i < 6; i++) {
    if (!s_pendLen) s_pendLen = xStreamBufferReceive(s_txBuf, s_pend, chunk, 0);
    if (!s_pendLen) return;
    if (s_uart.write(s_pend, s_pendLen) != s_pendLen) return;  // stack busy: try again next pass
    s_pendLen = 0;
  }
}

bool updateNotify(const uint8_t*, size_t) { return false; }

void printStatus(Print& out) {
  if (!g_settings.ble) {
    out.print("Bluetooth: off (set ble on, then reboot)\r\n");
  } else if (!s_running) {
    out.print("Bluetooth: on, but did not start (reboot to apply)\r\n");
  } else {
    BLEConnection* c = Bluefruit.connected() ? Bluefruit.Connection(Bluefruit.connHandle()) : nullptr;
    out.printf("Bluetooth: %s, %s, MTU %u, %lu connects, %lu bytes dropped\r\n", s_name,
               connected() ? "client connected" : "advertising", c ? (unsigned)c->getMtu() : 23u,
               (unsigned long)s_connects, (unsigned long)s_dropped);
  }
}

}  // namespace ble
#endif  // ARDUINO_ARCH_NRF52
