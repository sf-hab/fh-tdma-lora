# Third-party software

The firmware is built with these libraries (PlatformIO downloads them; see platformio.ini):

| Component | License | Source |
|-----------|---------|--------|
| Arduino core for ESP32 (Espressif), via platform espressif32 6.9.0 | LGPL-2.1 | https://github.com/espressif/arduino-esp32 |
| ESP-IDF libraries (Espressif) | Apache-2.0 | https://github.com/espressif/esp-idf |
| RadioLib 7.1.2 (Jan Gromeš) | MIT | https://github.com/jgromes/RadioLib |
| TinyGPSPlus 1.1.0 (Mikal Hart) | LGPL-2.1-or-later | https://github.com/mikalhart/TinyGPSPlus |
| ESP8266 and ESP32 OLED driver for SSD1306 4.6.1 (ThingPulse) | MIT | https://github.com/ThingPulse/esp8266-oled-ssd1306 |
| NimBLE-Arduino 2.5.2 (h2zero) | Apache-2.0 | https://github.com/h2zero/NimBLE-Arduino |
| Adafruit nRF52 Arduino core (Adafruit; FreeRTOS, Bluefruit, LittleFS, TinyUSB), RAK builds, via platform nordicnrf52 10.6.0 | MIT (core and libraries), LGPL-2.1 (Arduino API files) | https://github.com/adafruit/Adafruit_nRF52_Arduino |
| Nordic S140 SoftDevice (in the RAK bootloader, not in this firmware) | Nordic 5-clause license | https://www.nordicsemi.com |
| RAK4631 pin map, `variants/WisCore_RAK4631_Board` (RAKwireless, from Arduino/Adafruit) | LGPL-2.1-or-later | https://github.com/RAKWireless/RAK-nRF52-Arduino |
| ESP32 Codec2 (Meshtastic build of Codec2), voice builds | Source files LGPL-2.1; repository LICENSE GPL-3.0 | https://github.com/meshtastic/ESP32_Codec2 |

The firmware's own code is under the GNU General Public License, version 3 or (at your
option) any later version: see [LICENSE](LICENSE).
