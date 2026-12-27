# The firmware without a board

Runs the real firmware image in QEMU: both tasks, FreeRTOS, the real heap, flash
and LittleFS, the web page, and the real price server over TLS. Only the WiFi
part is replaced, because the emulator has no WiFi chip; the board is on QEMU's
network card instead.

```
pio run -e emulator
python3 sim/emulator/check.py                 # everything, about 2 minutes
python3 sim/emulator/emulator.py "log tls. connected" "wait 5" "shot list" "mem"
```

Pictures of the screen and the serial log land in `sim/emulator/build/`. While
it runs, the ticker's web page is on <http://127.0.0.1:8061/settings>.

## What it needs

- An API token in `src/secrets.h` (not in the repo). The WiFi name and password
  there may be anything but empty: an empty one starts the setup mode.
- Espressif's QEMU: the `qemu-xtensa-softmmu-esp_develop_*` archive from
  <https://github.com/espressif/qemu/releases>. Put it on the `PATH` or in
  `QEMU=/path/to/qemu-system-xtensa`. On Debian also `apt install libslirp0
  libsdl2-2.0-0 libpixman-1-0`.
- Python with Pillow.

## What it can and cannot tell

- **Memory is what it is good for.** `lowest` is the least that was ever free.
  40 KB stand in for the WiFi driver (`wifi_mgr.cpp`), chosen so that 1.1.0 has
  about as much left as it had on a board. Compare versions with each other; the
  last word is `GET /api/health` on a real board.
- **Times mean nothing.** Every access to the flash takes ~10 ms instead of
  microseconds, saving the settings takes seconds, a TLS handshake 5 to 10. The
  watchdogs are off for that reason: a task that hangs shows up as a step that
  never finishes.
- No panel, touch controller, battery or WiFi trouble: those need the board.
- `esp_eth_mac_openeth.c` and `openeth.h` are Espressif's, unchanged from
  ESP-IDF 4.4.7 (Apache 2.0). The Arduino core leaves them out.
