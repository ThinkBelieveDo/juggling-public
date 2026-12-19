# juggling-public

Open-source companions for [Juggling](https://getjuggling.com), the time tracker.

| Folder | What it is |
|---|---|
| [`desk-display/`](desk-display/) | Firmware for a small desk display that shows your running timer and starts or stops it with a touch. Runs on the Heltec / NMMiner NM-TV-154, a ready-made ESP32 board: no soldering. |
| [`examples/python/`](examples/python/) | A short script that prints your timer and follows it live. |

Both use the Juggling API, described at
[getjuggling.com/docs/api](https://getjuggling.com/docs/api). API keys are made in
Juggling under Settings → API keys and work on every plan, including Free.

Code here is MIT licensed (see [LICENSE](LICENSE)). The desk display firmware is built
with third-party libraries under their own licences: see
[desk-display/THIRD_PARTY_NOTICES.md](desk-display/THIRD_PARTY_NOTICES.md).

Questions: developers@thinkbelievedo.com
