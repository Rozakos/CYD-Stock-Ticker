# AGENTS.md — handoff notes for Claude / coding agents

This file gives the next session enough context to keep going without
re-deriving everything from scratch. Treat it as living docs — keep it short
and current; delete stale notes rather than leaving them.

## What this project is

ESP32-2432S028R "Cheap Yellow Display" firmware: a 320×240 stock ticker.
List screen of symbols (session-aware status bar with portfolio day P/L,
night palette outside regular hours), detail screen with a live-refreshing
chart, on-device settings info screen, and a small web admin at `/settings`
for editing the API bearer token / symbols / share quantities / refresh
interval. Provisioning: captive portal + BLE GATT (unprovisioned boots only);
provisioned devices advertise over mDNS for the Rozakos Home app. Data source
is a self-hosted yfinance proxy at `https://rozakos.eu/stocks/api/v1`
(repo: Rozakos/stock-api).

## Stack & invariants

- **PlatformIO** env `cyd`, board `esp32dev`, Arduino-ESP32 framework.
- **LVGL 9.6** (pulled by `lvgl @ ^9.2.2`: the caret resolves up). LVGL config
  lives in `include/lv_conf.h`; the project uses `LV_CONF_INCLUDE_SIMPLE` and
  `-I include` so this file is the single source of truth. Nearly every widget
  is switched off there: the screens paint themselves, see "Screens".
- **LovyanGFX 1.3.x** for ST7789 + XPT2046 (dual-USB ESP32-2432S028R
  revision; original single-micro-USB rev is ILI9341 — see "Known
  pitfalls" below). The `Touch_XPT2046` driver carries its own SPI pin
  config in this version — there is *no* `setBus()` method. See
  `src/display/lgfx_cyd.hpp`.
- **RGB565 byte order**: `LV_COLOR_16_SWAP 0` means LVGL writes
  little-endian RGB565 bytes to the flush buffer. Pass `swap = true` to
  `LGFX::writePixels(...)` so LovyanGFX byte-swaps to big-endian (MSB-first)
  before sending over SPI. Invariant: `LV_COLOR_16_SWAP=0` → `swap=true`.
  See `src/display/lvgl_bridge.cpp::flush_cb`.
- **ST7789 invert flag**: `cfg.invert = false` is correct for this board.
  `invert = true` sends the ST7789 INVON command which XORs every pixel with
  0xFFFF — producing complement colors (green → pink, red → cyan). Do NOT
  set `invert = true` even if it seems like it might be needed; it will
  silently invert every color channel. See `src/display/lgfx_cyd.hpp`.
- **Touch axis mapping is rotation-coupled.** The panel runs landscape
  (`setRotation(1)`) while the touch stays `offset_rotation=0`, so the touch's
  raw axes are rotated 90° vs the screen: `cfg.x_min/x_max` controls
  screen-**VERTICAL**, `cfg.y_min/y_max` controls screen-**HORIZONTAL**.
  Correct values: `x_min=3900, x_max=300` (vertical) and `y_min=200,
  y_max=3850` (horizontal). Touch is NOT mirrored — do **not** re-add the old
  per-widget left/right index reversal (the range-button `#if !SIM_BUILD` hack
  was removed). To flip an axis, reverse that axis's min/max ends.
- **TZ must be applied AFTER `configTime`.** `configTime(0,0,ntp…)` resets
  `TZ` to UTC internally, so set the local zone
  (`setenv("TZ", cfg::TIME_TZ); tzset()`) *after* it, or `localtime_r` returns
  UTC (the 1D axis showed 13:30 instead of 16:30 EET). See
  `main.cpp::bringUpStaServices`.
- **Two FreeRTOS tasks**, pinned: `uiTask` on core 1 (LVGL), `netTask` on
  core 0 (WiFi + HTTPS + web admin). They share `QuoteStore` and
  `SettingsStore` under a mutex. LVGL itself is single-threaded behind
  `g_lvglMu`; LVGL's own OSAL is set to `LV_OS_NONE` because ESP-IDF doesn't
  ship the `atomic.h` that LVGL's FreeRTOS OSAL expects.
- **JSON parsing**: ArduinoJson v7 with field filters, reading straight from
  the connection. `/stocks` is parsed one quote at a time; only `/history` is
  one document (60 points).
- **Lock order**: never take `g_lvglMu` while holding the store's lock
  (`QuoteStore::read` holds it while your lambda runs).
- **HTTPS**: one persistent HTTP/1.1 `WiFiClientSecure` + `HTTPClient`
  connection, verified against root CAs (`API_ROOT_CAS`, one loaded at a
  time to save heap; it moves to the next when a chain does not verify).
  **Never pin an intermediate**: Cloudflare swaps them on renewal, and the
  WE1 pin locked every board out on 2026-12-21.
  Requests consume `Content-Length` exactly; a failed reused socket reconnects
  and retries once. `cfg::API_TLS_VERIFY` defaults true.
- **stock-api auth**: every request sends `Authorization: Bearer <token>`
  AND a non-empty `User-Agent` (`cfg::API_USER_AGENT`). The UA is *not*
  cosmetic — Cloudflare bot-fight at the edge drops empty/default UAs
  before the request reaches the FastAPI app.
- **NimBLE and mbedTLS cannot coexist on this board.** With the BLE stack
  resident there is never a ~17 KB contiguous block for the TLS buffers —
  every HTTPS fetch fails with `MBEDTLS_ERR_SSL_ALLOC_FAILED` — and even
  `esp_bt_mem_release()` returns the controller's RAM as fragmented
  sub-16 KB heap regions. Therefore: BLE provisioning runs ONLY on
  unprovisioned boots (`main.cpp` gates `ble_prov::begin()` on empty WiFi
  creds); a successful provisioning ends with `ESP.restart()` into a clean
  provisioned boot; and provisioned boots call
  `esp_bt_mem_release(ESP_BT_MODE_BTDM)` in `setup()` to reclaim the ~50 KB
  the linked-in controller statically reserves. Do not re-enable BLE on
  provisioned boots without re-verifying quote fetches on target.
- **Partition table is `huge_app.csv`** (3 MB app, no OTA, ~896 KB LittleFS)
  — NimBLE pushed the image past min_spiffs' 1.9 MB slot. Changing partition
  tables requires a full flash erase, which loses the settings. The company
  icons live in its `coredump` partition (64 KB), see "Icons".

## Memory budget (the part that bites)

An open TLS connection holds ~40 KB and **a new one needs ~35 KB in one piece**.
Everything else has to leave that alone. Measured in `sim/emulator` (40 KB stand
in for the WiFi driver); "before" is 2026-12-26, with screens built from LVGL
widgets and PNG logos decoded into RAM:

| | 4 stocks before | now | 16 stocks before | now |
|---|---|---|---|---|
| free | 30 KB | 63 KB | 13 KB, then out of memory and a restart | 60 KB |
| largest block | 12-17 KB | 51 KB | 8 KB | 45 KB |
| lowest ever | 20 KB | 45 KB | 9 KB | 37 KB |

What keeps it that way:

- **Screens are painted, not built**: one LVGL object per screen, drawn with
  `ui/draw.h`. No widgets, no object per row.
- **Icons are drawn from flash.** Nothing is decoded on the board.
- **One quote is parsed at a time** and replaced in place in `QuoteStore`.
- **The web page goes out in chunks**, from one `PageModel` per request.
- **One display buffer of 320x16** (10 KB, static).
- **Never drop the TLS session to make room**: when the reconnect fails, prices
  are dead until the watchdog restarts the board.
- Keep the Bluetooth memory release on provisioned boots (see invariants).

After any change that allocates: `python3 sim/emulator/check.py`. On a board:
`GET /api/health` (free, largest, lowest, stack left per task, reason of the last
restart).

## Source layout

```
src/
  main.cpp                       FreeRTOS tasks, mutex, LittleFS, LVGL init
  config.h                       SCREEN_W/H, HISTORY_POINTS, SPARKLINE_POINTS
  secrets.h                      gitignored — seed bearer token + fallback WiFi creds
  secrets_example.h              template

  display/
    lgfx_cyd.hpp                 LovyanGFX panel + touch wiring
    lvgl_bridge.{h,cpp}          LVGL flush, touch and tick callbacks, the one
                                 320x16 buffer, dimming

  net/
    quote_store.{h,cpp}          Quote and History, what the screens show.
                                 Mutex-guarded; prices replaced in place.
    quote_fetcher.{h,cpp}        prices, charts, icons from the server over one
                                 persistent TLS connection
    icon_store.{h,cpp}           company icons in flash, drawn from there
    wifi_mgr.{h,cpp}             STA connect + open-AP fallback (CYD-Setup-XXXX)
    captive_portal.{h,cpp}       DNS hijack + AsyncWebServer /save for AP mode
    ble_provisioning.{h,cpp}     NimBLE GATT provisioning server (see
                                 docs/ble-provisioning-protocol.md)
    mdns_svc.{h,cpp}             mDNS responder: <deviceId>.local + _rozakos._tcp
    device_identity.h            MAC-derived device id shared by mDNS + /api/device-info
    web_admin.{h,cpp}            AsyncWebServer: /settings (+ /add /delete
                                 /undo /move /shares /power /password /login
                                 /logout), /logo.png, /api/{device-info,state,
                                 settings,health}
    web_admin_page.h             shared /settings HTML (also rendered by the sim)
    tls_ca_cert.h                trusted root CAs (Google, Let's Encrypt)

  power/battery.{h,cpp}          GPIO35 battery sense (docs/battery-sense.md)

  settings/
    settings_store.{h,cpp}       LittleFS-backed runtime settings (wifi creds,
                                 symbols, favourites, shares "SYM=QTY,..." CSV)

  ui/
    draw.{h,cpp}                 text, boxes, curves, icons, buttons: what the
                                 screens paint with
    list_screen.{h,cpp}          status bar (wifi / session title + sun-moon /
                                 portfolio P/L / gear), night palette, rows
    detail_screen.{h,cpp}        chart of one stock, silent auto-refresh
    settings_screen.{h,cpp}      read-only info + QR code of the web page
    wifi_setup_screen.{h,cpp}    QR code + instructions shown in AP mode
    confirm.{h,cpp}              yes-or-no question over the current screen
    splash.h, brand_data.h       boot logo

  util/
    web_checks.h web_auth.h      input checks, origin check, password hash,
    sha256.h battery_math.h      sessions, battery curve, dimming. No Arduino
    dimmer.h                     deps: host-tested in test/test_logic
    price_text.h fnv.h           prices as text, axis steps, FNV-1a hash
    interpolate.{h,cpp}          smooth curve through the points, no heap
```

## How features wire together

- **Session-aware status bar + night palette** (`list_screen.cpp`): the first
  stock with a price speaks for the whole list. Its `Quote::session`
  (`market_state`, or told from whichever extended price is a number on older
  APIs) picks the title, the sun or moon and the `DAY`/`NIGHT` palette. There
  are no per-row moons: the session is signalled globally only.
- **Right slot of the status bar** (`load_status_text`), in this order: why there
  are no prices yet (`cert error`, `token refused`, `HTTP n`, `no server`) ->
  amber `stale Ns` after two refresh intervals + 5 s -> value of the holdings
  with today's move (extended-hours price against the previous close) -> time of
  the last update. Too narrow for everything: the title shortens, then goes.
- **Repainting**: `tick()` works out what a row or the bar should show, compares
  it with what is on the screen and invalidates only the boxes that changed. A
  paint handler only reads; it runs once per strip of 16 lines.
- **Detail silent auto-refresh**: the chart asks again whenever
  `QuoteStore::revision()` changes. Every request has a generation (`gen`); the
  store drops an answer to anything but the latest one. A refresh that fails
  keeps the chart that is there.
- **Small curves in the list**: from the same `/stocks` reply (`closes[]`, the
  newest `SPARKLINE_POINTS`), no extra requests.
- **Detail history / range contract**: range buttons request
  `/history/{SYMBOL}?range=<token>` where tokens are `1d`, `1w`, `1mo`,
  `6mo`, `1y`, `5y`, and `max`. The API server is responsible for selecting the
  correct date/window and returning ordered `points[]` with `ts` and `last`
  plus top-level `interval` (`intraday` or `daily`). The firmware does not
  calculate which dates belong to "1W" or fetch from Google/Yahoo directly.
  The gain it shows is first point to last point of the reply; for 1D it is the
  last point against `prev_close`.
  - **Default tab is 1D**, drawn against the clock: the axis spans the whole
    window (04:00-20:00 New York with `prepost=1`, else the session) and the
    curve ends at the last trade. Coins trade all day and are drawn evenly.
    `&limit=N` is sent on every range and the server MUST honor it.
  - **Time labels follow the range**: 1D `HH:MM` in local time, up to a year
    `DD MMM`, up to two `MMM YY`, beyond that the year.
  - **Navigation**: an explicit back button top right. Tapping the chart does
    nothing.
- **Icons** (`net/icon_store`): the server prepares them (36x36, RGB565 plus one
  alpha byte per pixel, 3,888 bytes) and sends each one's version as `logo` in
  `/stocks`; `null` means "not yet", which is not an error. `fetchNextIcon`
  downloads one missing or outdated icon per pass of the net task, when nobody
  waits for a chart. They are written to the `coredump` partition, one 4 KB
  sector each, header last, and LVGL draws them straight from memory-mapped
  flash: no decoder, no RAM, no limit below the 16 stocks. Two letters stand in
  while there is none. At boot the core-dump library takes the first icon for a
  broken core dump and logs `Incorrect size of core dump image`: harmless. **Nothing is bundled in the firmware**, and icon files
  never go into this public repo (their licences forbid it).
- **Settings screen**: read-only, with a QR code of the web page. Editing
  happens there (no on-device keyboard).

## Web admin, battery, dimming, boot logo (1.2.0)

- **Every form post goes through `may_change`** (same-site + login). New
  routes must too. GET `/api/*` stays open for the Rozakos Home app, which
  sends no password.
- **Page writers must be side-effect free** and read only the `PageModel`:
  they re-run for every chunk. CSS and script are inline on purpose (fewer
  parallel connections on this heap); only logo and favicon are extra
  requests, cached for good (`?v=` in the URL, bump it when they change).
- **Logo artwork** (`sim/brand_src/`) is never recoloured or redrawn; on dark
  backgrounds it sits on white. `python sim/build_brand.py` regenerates
  `src/ui/brand_data.h`.
- **The boot logo stays up because `uiTask` does not call LVGL until netTask
  has chosen a screen** (20 s cap). It is drawn from RLE with no heap; do not
  switch it to `drawPng` (its decoder buffers would cut the boot-time block).
- **Battery ADC**: `adc_power_acquire()` on first use, because powering the
  SAR ADC glitches GPIO36/39 (touch IRQ/MISO). Nothing touches the ADC while
  the monitor is off.

## Surprising percentages

Compare with the server before touching the UI: `GET /history/{symbol}?range=1w`
and take `(last - first) / first`, or for 1D `last` against `prev_close`. A
difference from Google is nearly always the server's window or an adjusted
price, not the firmware.

## Build / verify

```
pio run -e cyd                     # compile + link
pio run -e cyd -t upload           # flash firmware
pio device monitor                 # serial @ 115200
```

Do not use `-t uploadfs`: it replaces the file system, settings included.

Without a board, in this order:

```
pio test -e native                              # prices, curves, passwords, battery
sh sim/web_mock/build.sh && python3 sim/web_mock/check.py     # the web page
cmake -S sim -B sim/build -DSIM_HEADLESS=ON -G Ninja
cmake --build sim/build --target ui_check fetch_check cyd_sim
(cd sim/build && ./ui_check && ./fetch_check)   # screens by touch; downloads
pio run -e emulator && python3 sim/emulator/check.py         # the real firmware
```

PIO path on Windows: `%USERPROFILE%\.platformio\penv\Scripts\pio.exe`.

## Conventions

- C++17, two-space indent, `lower_snake` namespaces, `CamelCase` types,
  `g_` prefix for file-locals.
- Comments only when the *why* is non-obvious. Avoid restating what the
  code does.
- Don't introduce new abstractions for hypothetical needs. The codebase
  prefers one explicit way per feature.
- Screens: one LVGL object per screen (`draw::create`), painted in its
  `LV_EVENT_DRAW_MAIN` with `ui/draw.h`. No labels, buttons or containers: they
  cost ~3 KB of heap per stock, and most are switched off in `lv_conf.h`.

## Known pitfalls / footguns

- **`LV_USE_OS LV_OS_FREERTOS`** pulls in `lv_freertos.c` which
  `#include "atomic.h"` — missing on ESP-IDF. Stay on `LV_OS_NONE`.
- **`Touch_XPT2046::setBus()` does not exist** in this LovyanGFX. SPI pins
  go directly into the touch config struct.
- **Quote/History String + Arduino.h**: any header that uses `String` must
  `#include <Arduino.h>` itself; don't rely on the includer.
- **BLE starves TLS** (see invariants): never start NimBLE on a boot that
  needs quote fetches. `NimBLEDevice::deinit` does NOT return the
  controller's RAM; `esp_bt_mem_release` returns it fragmented.
- **Never build the web page in one piece** (`AsyncResponseStream`, a `String`):
  it grows by realloc-and-copy and `std::bad_alloc` cannot be caught here
  (`-fno-exceptions`), so the board restarts. `/settings` goes out in chunks.
- **Fonts**: the built-in Montserrat has no "—" and no "…"; use "-" and "...".
- **Never scan for networks inside a web request** (`WiFi.scanNetworks()`):
  `async_tcp` has a watchdog of 5 s. The captive portal scans once before it
  starts.
- **lwIP can wedge with WiFi still associated** (TCP PCB exhaustion after a
  connection burst): inbound HTTP dies AND outbound connects time out
  forever. The netTask transport watchdog reboots after 5 consecutive fetch
  cycles with zero HTTP responses (`fetcher::sawHttpResponseThisCycle` —
  any status >0 counts, so a bad token 401-ing forever can never
  reboot-loop the device).

## Simulator and emulator

- `sim/` compiles the project's screens, stores and web page for the PC, against
  a thin Arduino shim (`sim/compat/`, grow it lazily). It draws PNGs
  (`cyd_sim --headless --out=...`), opens a window with SDL2, and holds the
  automatic checks. See `sim/README.md`. **Look at the pictures after every UI
  change.**
- `sim/emulator/` runs the real firmware image in QEMU with the real server
  behind it. The place to look at memory. See `sim/emulator/README.md`.

## CI (self-hosted Jenkins)

`https://jenkins.rozakos.eu` — job **`CYD-Stock-Ticker-MB`**, a *multibranch* pipeline defined
by the `Jenkinsfile` in this repo. Every push to `main` builds, runs the Unity unit tests (`pio test -e native`) and reports the image size against the 3 MB `huge_app` slot. Triggered by
a GitHub webhook through a Cloudflare Tunnel, with a 5-minute rescan as a fallback.

### Releasing

Push a `v*` tag and CI publishes a GitHub Release with `firmware.bin` attached:

```bash
git tag -a v1.2.0 -m "v1.2.0"
git push origin v1.2.0          # tags do NOT go with a plain `git push`
```

`scripts/publish_release.py` does the upload. It is idempotent — rebuilding an
already-released tag reuses the release and replaces the asset rather than
failing.

### Things that will trip you up

- **`src/secrets.h` is gitignored, so a clean clone cannot compile.** CI copies
  ``src/secrets_example.h`` into place, exactly as you would by hand. That means CI proves the
  code *compiles*; the published artifact carries no credentials: a new
  board starts in setup mode and needs the server token on its web page.
- **A tag is a snapshot.** Rebuilding an old tag runs the `Jenkinsfile` *from that
  commit*, not the current one. Tags predating a pipeline fix will keep failing,
  and that is correct.
- **Multibranch is required, not a preference.** Jenkins polls with
  `git ls-remote -h`, which lists heads only and cannot see tags at all — a plain
  pipeline-from-SCM job never notices a pushed tag whatever its branch specs say.
- **Build strategies are a whitelist.** If you edit them in the Jenkins UI, keep
  *both* the tag and branch strategies; configuring only tags silently stops
  `main` building.

## Recently shipped (older: `git log`)

- **1.2.0** (2026-12-27). Goes on over USB (no OTA); settings survive, the old
  logo files are deleted on the first start. **Tested on the PC and in the
  emulator, not yet on a board.** Check there first: touch and its wake-up from
  dimming, the battery reading, and `GET /api/health` after a day.
  - Screens painted instead of built from widgets, icons prepared by the server
    and drawn from flash, prices parsed one at a time: see "Memory budget".
  - Clearer screens: prices up to 742,100 and down to 0.0342 fit, long symbols
    are not cut, 1D runs against the clock, QR code on the settings screen, a
    way back after "no data".
  - Web page: messages, undo, reorder, live prices, holdings, limit of 16 stocks,
    optional password. Battery sense, idle dimming, boot logo.
- **1.1.0** (2026-12-23), certificate lockout and recovery:
  - rozakos.eu was renewed under Google WE6 on 2026-12-21 and the pinned WE1
    failed every request. Trust is now a list of roots, see the invariants.
  - A failed refresh keeps the last prices and their time, and retries within
    60 s.
  - A board that fell back to its setup AP after a power cut retries the saved
    network every 90 s. The dead-network restart backs off from 5 to 60 cycles
    if a restart did not help.
  - Settings are written to a new file and renamed, so a power cut cannot wipe
    them.
