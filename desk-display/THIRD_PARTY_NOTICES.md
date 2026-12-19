# Third-party software in the desk display firmware

The firmware built from this folder includes the software below. Each is used under its own
licence; full texts are in [`licenses/`](licenses/).

| Component | Version | Licence | Source |
|---|---|---|---|
| Arduino core for ESP32 (pioarduino) | 3.3.x | LGPL-2.1-or-later | https://github.com/espressif/arduino-esp32 |
| ESP-IDF (incl. Mbed TLS, lwIP, FreeRTOS) | 5.5 | Apache-2.0 (components under their own permissive licences) | https://github.com/espressif/esp-idf |
| WebSockets (links2004) | 2.7.3 | LGPL-2.1 | https://github.com/Links2004/arduinoWebSockets |
| WiFiManager (tzapu) | 2.0.17 | MIT | https://github.com/tzapu/WiFiManager |
| ArduinoJson | 7.2.1 | MIT | https://github.com/bblanchon/ArduinoJson |
| GFX Library for Arduino (moononournation) | 1.6.9 | BSD (Adafruit GFX licence) | https://github.com/moononournation/Arduino_GFX |
| U8g2 (fonts) | 2.36.18 | BSD-2-Clause; fonts under the licences listed in its file | https://github.com/olikraus/u8g2 |

Exact versions are pinned in [`platformio.ini`](platformio.ini).

## LGPL components

The Arduino core and the WebSockets library are under the GNU Lesser General Public
License 2.1 ([text](licenses/LGPL-2.1.txt)). They are linked into a single firmware image.
This folder is the complete source of the rest of that image, with the build configuration,
so you can rebuild it, change or replace those libraries, and flash the result.
On request we will also send the exact library sources used for any release:
developers@thinkbelievedo.com.
