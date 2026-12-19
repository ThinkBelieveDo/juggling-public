# Juggling desk display

Firmware for a small desk screen that shows your running [Juggling](https://getjuggling.com)
timer, with the animated Juggling clock, and starts or stops it with a touch.

- **Board:** Heltec / NMMiner NM-TV-154 (sold under either name, white or yellow; the same
  board inside): an ESP32 with a 1.54" 240×240 screen and a touch pad on
  top, powered and programmed over USB-C. Nothing to solder.
- **Updates:** live over a WebSocket, with a check every 5 minutes as a safety net.
- **Button:** hold the top pad for half a second and let go to start or stop your timer.
  A press started from the display creates an entry without a project; you file it later
  in Juggling. Holding 5 seconds opens setup.

## What you need

- The board above, and a USB-C data cable.
- A Juggling API key (Settings → API keys). **See your timer** shows the timer;
  add **Start and stop your timer** to use the button.

## Build and flash

With [PlatformIO](https://platformio.org):

```sh
cp local.ini.example local.ini      # set your serial port, by its /dev/serial/by-id/ name
pio run -e nmtv154 -t upload
pio test -e native                  # the logic tests, on your computer
```

The first build takes a while: it rebuilds the Arduino framework with TLS 1.3 turned on.

`tools/release.sh 1.2.3` builds the separate parts plus a manifest for
[ESP Web Tools](https://esphome.github.io/esp-web-tools/), into `dist/`.

## Set it up

On first start the display opens its own Wi-Fi network and shows its name and password.
Join it from a phone and a page asks for your Wi-Fi, your API key and your time zone.

It can also be set up over the USB cable, from the guide at
[getjuggling.com/docs/desk-display](https://getjuggling.com/docs/desk-display). The cable
protocol is in [`include/serial_setup.h`](include/serial_setup.h).

## Licence

MIT (see [../LICENSE](../LICENSE)). The built firmware also contains third-party code under
its own licences, including LGPL-2.1: see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
