# LVGL desktop simulator

A host build of the project's UI screens so changes can be previewed without
flashing the device. Used by Claude to "see" what the UI looks like after a
change (the headless mode dumps a PNG that the agent then reads).

## Toolchain

Requires a host C++ toolchain. The repo's flow is MSYS2 + MinGW + SDL2:

```powershell
winget install -e --id MSYS2.MSYS2
C:\msys64\usr\bin\bash -lc "pacman -Sy --noconfirm"
C:\msys64\usr\bin\bash -lc "pacman -S --needed --noconfirm `
  mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja `
  mingw-w64-x86_64-SDL2 mingw-w64-x86_64-pkgconf"
```

## Build & run

Without SDL2 (Linux, PNG output only):
`cmake -S sim -B sim/build -DSIM_HEADLESS=ON && cmake --build sim/build -j2`.
`--screen=splash` renders the boot logo; `BATT_PIN_MV=1930` shows the battery.
For the web admin with live handlers see `sim/web_mock/`.

```powershell
.\sim\build_sim.ps1

cd sim/build
.\cyd_sim.exe --window                                # interactive SDL window
.\cyd_sim.exe --headless --screen=list     --out=list.png
.\cyd_sim.exe --headless --screen=detail   --symbol=AAPL --out=detail.png
.\cyd_sim.exe --headless --screen=settings --out=settings.png
.\cyd_sim.exe --web-settings=settings_web.html
```

Flags:

- `--window` / `--headless` — pick a display mode (default `--window`).
- `--screen=list|detail|settings|wifi|splash` — which screen to render.
- `--symbol=AAPL` — symbol to show in detail mode.
- `--out=path.png` — write a PNG snapshot after warmup (works in either mode).
- `--ticks=N` — warmup frames before the snapshot (default 10).
- `--click=X,Y` / `--longpress=X,Y` — inject a tap / long press after warmup
  (long press holds 600 ms; LVGL's threshold is 400 ms).
- `--icons=folder` — company icons, one `<SYMBOL>.bin` each, as the server sends
  them: `GET /logo/AAPL?size=36&format=rgb565a8`. Without it: letters.
- `--web-settings=path` renders the same Rozakos-branded web admin HTML used
  by firmware `/settings` to a file, then exits. Open the generated HTML in a
  browser to look at it; with live handlers it runs in `sim/web_mock/`.

## Automatic checks

```
cmake -S sim -B sim/build -DSIM_HEADLESS=ON -G Ninja
cmake --build sim/build --target ui_check fetch_check
(cd sim/build && ./ui_check && ./fetch_check)
```

- **`ui_check`** (Linux) uses all screens like a finger does, with watchlists
  from none to 16 stocks, and watches how much memory they keep.
- **`fetch_check`** lets the downloads run against a scripted server that sends
  its replies whole, in crumbs, cut off, garbled or not at all.

`sim/web_mock/check.py` does the same for the web page. The firmware itself, with
its tasks, its memory and the real server, runs in the emulator:
[`emulator/`](emulator/README.md).

## How it's wired

- **Same screen sources as the firmware.** `src/ui/*.cpp` and
  `src/net/quote_store.cpp` and `src/settings/settings_store.cpp` are
  compiled into the sim verbatim. Display, networking, and main are
  swapped out.
- **Same web-admin renderer as the firmware.** `--web-settings=...` calls
  `src/net/web_admin_page.h`, which is also used by `src/net/web_admin.cpp`.
  Keep web-admin markup there so firmware and browser previews do not drift.
- **Arduino shim** lives in `sim/compat/` (`Arduino.h`, `WiFi.h`,
  `LittleFS.h`, `freertos/*`). Only the surface actually used by the
  files above is implemented. `String`, `millis`, `log_i`, FreeRTOS
  semaphores, a host-backed `LittleFS`, and a `WiFi` that always
  reports connected. Settings are persisted to `sim_data/settings.json`
  (gitignored) so changes survive between runs.
- **LVGL display** is software-rendered into an RGB565 framebuffer.
  In `--window` mode the framebuffer is also blitted into an SDL2
  texture at 2× scale. In `--headless` mode SDL is never initialized.
- **Flash** is a block of memory (`compat/esp_partition.h`): `icon_store.cpp`
  runs unchanged on it.
- **Fake data previews the session-aware UI.** `fake_data::seed` marks NVDA
  post-market and TSLA pre-market (`Quote::session`), so the list renders
  the AFTER HOURS night palette + status-bar crescent out of the box, and
  `sim_main` seeds sample holdings (AAPL ×10, NVDA ×2) once so the portfolio
  total + day P/L readout shows in the bar's right slot. History responses
  are stamped with the request generation (`HistoryRequest::gen`), matching
  the firmware's silent-refresh contract.
