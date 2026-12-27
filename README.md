# CYD Stock Ticker

Stock ticker firmware for the ESP32-2432S028R "Cheap Yellow Display".

A printable desk case is in [`case/`](case/README.md).

Architecture overview: [`docs/firmware-architecture.html`](docs/firmware-architecture.html).

- **Stack**: PlatformIO + Arduino-ESP32, LovyanGFX, LVGL 9.x, ArduinoJson v7, ESPAsyncWebServer.
- **Tasks**: LVGL UI pinned to core 1, networking (WiFi + HTTPS + web admin) on core 0. UI never blocks on the network.
- **Display**: ST7789 240×320, landscape (320×240), display inversion OFF (`invert = false`). Touch via XPT2046 on a separate SPI bus. Targets the dual-USB (USB-C + micro-USB) ESP32-2432S028R revision; the original single-micro-USB rev ships with an ILI9341 — see `src/display/lgfx_cyd.hpp` if you're on that one.
- **Data source**: self-hosted yfinance proxy at `https://rozakos.eu/stocks/api/v1` (bearer-token auth). Repo: [Rozakos/stock-api](https://github.com/Rozakos/stock-api).

## UI tour

- **List screen** — one row per symbol with the company icon (two letters while there is none), a 10-point sparkline, current price, and percent change with a colored up/down arrow. During pre/after-market the row headlines the extended-hours print and its change vs the regular close (Revolut-style). Scrolls on by itself when the list overflows, until somebody touches the screen. Hold a row to mark a favourite, which moves to the top. Outside regular hours the whole screen shifts to a purple-tinted night palette.
- **Detail screen** — tap any row. Icon, large price (live, extended-hours-aware), percent change, and an area-filled trend chart with Y-axis price ticks, X-axis time/date ticks, and a current-price marker dot. A range selector (1D / 1W / 1M / 6M / 1Y / 5Y / Max) sits above the chart; **1D is the default and renders progressively** — the X axis spans the whole **extended-hours window (04:00–20:00 ET)** with faint divider lines at the regular open/close, its four time ticks snapped to the window edges and those dividers, and the line fills only the elapsed part of the day. Before the regular session opens this shows the live pre-market move; without the extended window (older server) it falls back to the regular session alone. 1D colors by day change vs the previous close (a gap-down day that climbs off the open still reads red); other ranges color first-to-last of the window. The displayed range silently re-fetches whenever a quote refresh lands, so the chart tracks the live session. A **back button** at the top-right returns to the list; tapping the chart does nothing.
- **Start screen** — the Rozakos Industries logo on white while the board boots and joins Wi-Fi.
- **Status bar** — wifi indicator (green glyph when connected, red "no link" otherwise; tap it to forget the network and reboot into WiFi setup); a session-aware center title (PREMARKET / MARKET OPEN / AFTER HOURS / MARKET CLOSED from the API's `market_state`, with an amber sun disc while open and a crescent moon otherwise; static "MARKETS" fallback when the API omits the field); the right slot shows the portfolio total with day P/L when share quantities are configured (green/red, extended-hours-aware vs previous close), an amber "stale Ns" warning when no refresh lands for two intervals (+5 s), or the last-update HH:MM:SS clock otherwise; and a gear icon that opens the settings screen. With the battery monitor on, a battery icon with a rough percent (`?` = no reading) joins it and the titles shorten.
- **Settings screen** — tap the gear. Read-only: network and signal, how often prices are fetched, whether a server token is saved, and the version, plus a QR code and the `http://<ip>/` address of the web page where everything is changed. When a web password is set, a **Remove password** button appears. A **back button** at the top-right returns to the list.
- **WiFi setup screen** — shown on first boot (or when no saved network connects): a QR code to join the device's setup AP plus a captive-portal page to enter credentials. Live status (Connecting… / Connected / failure reason) is shown on-device so no serial console is needed. Unprovisioned boots also advertise a BLE GATT provisioning service (`CYD-Ticker-XXXX`) for the Rozakos Home app — see `docs/ble-provisioning-protocol.md`. Once provisioning succeeds the device reboots into ticker mode; provisioned boots never start BLE (NimBLE's RAM footprint starves the TLS client — see AGENTS.md) and are discoverable over mDNS instead (`cyd-ticker-xxxx.local`, `_rozakos._tcp`, plus `GET /api/device-info`).

## Build & flash

1. Install [PlatformIO](https://platformio.org/) (VS Code extension or CLI).
2. Copy `src/secrets_example.h` to `src/secrets.h` and fill in `API_TOKEN_SEED` (bearer token for the stock-api). Leave the Wi-Fi empty to choose it on the first start, with the QR code on the screen or the Rozakos Home app over Bluetooth. `src/secrets.h` is gitignored.
3. `pio run -e cyd -t upload` to build & flash. `pio device monitor` to watch logs.

The partition table is `huge_app.csv` (3 MB app, no OTA, ~896 KB LittleFS).
LittleFS holds the settings (`/settings.json`), so do not run `uploadfs` or an
erase on a board in use. The company icons live in the `coredump` partition.

## First-boot token seeding

`API_TOKEN_SEED` in `secrets.h` is only used when no `/settings.json` exists in
LittleFS. After first boot, the runtime token in LittleFS takes over and is
managed via the `/settings` web UI. Once the device is provisioned you can
blank `API_TOKEN_SEED = ""` and reflash to produce a token-free image.

If you want to re-seed, erase the filesystem:

```
pio run -t erase
pio run -t upload
```

## Web admin

After boot, the serial monitor (and the on-device settings screen) prints the
device IP. Open `http://<device-ip>/settings`.

- **Status line**: market state, "Updated N s ago", battery (if on). Old prices,
  no prices and a lost connection are said plainly and the numbers are greyed.
- **Stocks** (up to 16): price, change and extended-hours price, refreshed every
  15 s while the tab is visible. Drag to reorder, or use **Edit** on a row for
  shares, up/down and **Remove** (with Undo until the next removal or restart).
- **Holdings**: with shares set, each row shows its value and the top shows a
  total with today's change. The data carries no currency, so a total appears
  only when every held symbol is a US ticker, an A/B share class or a `-USD`
  pair; otherwise the page says which one stopped it.
- **Settings cards**: refresh time and API token; battery and screen dimming;
  password.

Everything except live prices, drag and the Show buttons works without
JavaScript.

### Password

Off by default. When set, the web page and every change need it (login form,
session cookie, 5 wrong tries lock for 30 s). The board stores a salted hash.
**This is plain HTTP on your home network**: the password keeps others out of
the page, but it is not encrypted on the way. **Forgot it?** On the ticker tap
the gear, then **Remove password**.

Left open on purpose, so the Rozakos Home app keeps working (it sends no
password): `GET /api/device-info`, `GET /api/state` and `GET /api/settings`
(what the screen already shows; the token is never returned).
`POST /api/settings` answers 401 with a message the app displays. The Wi-Fi
setup portal is not covered by the password.

Changing requests from another website are refused (Origin and Host checks).

### Battery and screen

The battery monitor is off by default and needs a sense wire:
[`docs/battery-sense.md`](docs/battery-sense.md). Dimming: **Automatic** never
dims, or dims after 1 minute with the monitor on. The touch that wakes the
screen does nothing else.

Changes persist to `/settings.json` and apply without a reboot. Updating from
1.1.0 keeps the settings (same partition table; do not erase).

### Working on the page without a board

```
sim/web_mock/build.sh            # needs g++ and one `pio run -e cyd`
python3 sim/web_mock/check.py    # end-to-end checks of the real handlers
cd /tmp && /path/to/sim/web_mock/build/web_mock 8931   # then open :8931
```

The pages are sent as chunked responses with no page-sized buffer: each chunk
re-runs the writer and skips what was sent, from a `PageModel` copied once per
request. With 16 stocks the page is about 29 KB.

## Adding / removing tickers

Use the web UI: add a ticker under `Stocks`, or open a row's `Edit` to remove
it. Next refresh picks up the new list.

## Icons

The server prepares every company icon: 36x36 pixels, ready to draw. The ticker
downloads each one once (`GET /logo/{symbol}?size=36&format=rgb565a8`), keeps it
in flash and draws it from there, so icons take no memory and are still there
after a restart. When the server has a better one, its version number in
`/stocks` changes and the ticker fetches it again. Nothing is bundled in the
firmware.

## stock-api endpoints

Base URL: `https://rozakos.eu/stocks/api/v1`. All calls send
`Authorization: Bearer <token>` and a non-empty `User-Agent`
(`CYD-Stock-Ticker/1.0 (ESP32)`) — Cloudflare bot-fight blocks empty UAs.

- **List**: `GET /stocks?symbols=AMD,NVDA,...` in batches of up to 16 symbols.
  Response `quotes[]` entries include `symbol`, pre-computed `last` and
  `change_pct`, plus a `closes[]` array used directly for the row sparkline and
  `logo`, the version of the company icon (8 hex digits, `null` while the server
  has none yet).
  Extended-hours fields: `market_state` (`PRE`|`REGULAR`|`POST`|`CLOSED`)
  drives the status-bar session title and night palette;
  `pre_market`/`pre_market_change_pct` and `post_market`/
  `post_market_change_pct` are numeric only during their session and feed the
  rows' extended-hours prices (change measured vs the regular close). Results
  are matched by symbol, so omitted or reordered entries do not shift data
  onto the wrong row. Server-side cached 10 min.
- **Detail**: `GET /history/{symbol}?range=<range>&limit=<n>` for the trend
  chart. `range` ∈ {`1d`, `1w`, `1mo`, `6mo`, `1y`, `5y`, `max`}. Response
  carries `interval` (`intraday`|`daily`) and `points[]` of `{ts, last}`
  (epoch seconds UTC); the firmware downsamples to `HISTORY_POINTS`,
  preserving the first/last point so the displayed % change matches the
  window. `range=1d` is sent with `&prepost=1`, which widens the response to
  the 04:00–20:00 ET window and adds `window_open`/`window_close` (epoch s,
  the X-axis bounds), `prev_close` (day-change baseline for the header) and
  `market_state`. `session_open`/`session_close` (epoch s) remain the regular
  open/close and become the divider lines inside that window. Without the
  window fields the chart spans the regular session alone; without either, the
  points are spread evenly. Sending `prepost=1` matters beyond the
  wider axis: before the regular session opens there is no REGULAR data for
  today, so the plain call returns **yesterday's** session instead. The
  server must apply `limit` for **all** ranges (notably `max`) so the payload
  stays small enough for the ESP32 to parse. Requires server Postgres history
  (`DATABASE_URL`); otherwise 503.

- **Icon**: `GET /logo/{symbol}?size=36&format=rgb565a8&v=<version>`, 3,888 bytes:
  36x36 RGB565 pixels, then one alpha byte per pixel.

The HTTP client keeps one HTTP/1.1 TLS connection alive across quote, icon, and
history requests. It sends `Accept-Encoding: identity`, consumes exact
`Content-Length` bodies where required, and reconnects once if a reused socket
is stale. TLS verifies the API server against the long-lived root CAs in
`src/net/tls_ca_cert.h` (Google and Let's Encrypt, the two Cloudflare issues
from), so a routine certificate renewal needs no new firmware; `cfg::API_TLS_VERIFY` defaults to `true`. Prices
are parsed one stock at a time straight from the connection.

## Hardware pinout (already wired in firmware)

| Function | Pin |
| -------- | --- |
| TFT MOSI | 13 |
| TFT MISO | 12 |
| TFT SCLK | 14 |
| TFT CS   | 15 |
| TFT DC   | 2  |
| TFT BL   | 21 |
| Touch MOSI | 32 |
| Touch MISO | 39 |
| Touch SCLK | 25 |
| Touch CS   | 33 |
| Touch IRQ  | 36 |
| Battery sense (optional) | 35 (P3 connector) |

LDR (GPIO 34) and RGB LED (GPIO 4/16/17) are not yet used.

## Troubleshooting

- **White screen, no draw**: confirm `board_build.partitions = huge_app.csv`
  is in effect and the build didn't run out of IRAM. Lower the SPI clock in
  `src/display/lgfx_cyd.hpp` from `40000000` to `27000000` if you see tearing.
- **Screen is scrambled / "noise" / wrong colors**: you likely have the
  wrong panel driver/inversion for your CYD revision. This dual-USB board uses
  ST7789 with `invert = false` (setting `invert = true` tints green→pink and
  red→cyan); the original single-micro-USB uses `Panel_ILI9341`. Swap the
  class and the `invert` flag in
  `src/display/lgfx_cyd.hpp`. Also confirm `flush_cb` in
  `src/display/lvgl_bridge.cpp` is calling `writePixels(..., true)` — the
  third arg byte-swaps RGB565 for MSB-first SPI panels (needed when
  `LV_COLOR_16_SWAP = 0` in `include/lv_conf.h`).
- **Touch off-center / mirrored**: this panel runs landscape
  (`setRotation(1)`) while the touch stays `offset_rotation=0`, so the touch's
  raw axes are rotated 90° vs the screen — `cfg.x_min/x_max` controls
  screen-**vertical** and `cfg.y_min/y_max` controls screen-**horizontal**. To
  flip left/right reverse the Y ends; to flip up/down reverse the X ends.
- **HTTP errors**: check serial for `HTTP <code> <url>`.

  | Code | Meaning |
  | ---- | ------- |
  | 400  | Symbol not in the NASDAQ+NYSE allowlist (refreshed daily server-side). Add it to `EXTRA_SYMBOLS` on the server if it's a valid ticker the universe doesn't carry (crypto, indices). |
  | 401  | Bad or missing bearer token. Rotate it via `/settings`. |
  | 403  | Most likely the User-Agent (Cloudflare bot-fight). `cfg::API_USER_AGENT` must be set before `http.GET()` — already wired in `quote_fetcher.cpp`. |
  | 502  | Yahoo upstream failed and the server had no cached fallback for this symbol. Usually transient; the next refresh works. |
  | 503  | `/history` is unreachable because the server's `DATABASE_URL` isn't configured. List screen still works. |

  `cert error` in the status bar means the device clock did not synchronize or
  the API moved to a root CA that is not in `src/net/tls_ca_cert.h`. Add the
  root there rather than disabling verification; `cfg::API_TLS_VERIFY = false` is intended only
  for temporary diagnosis.

  Smoke-test from any machine to isolate device vs server:
  ```
  curl -H "Authorization: Bearer <token>" \
       -H "User-Agent: stock-ticker/1.0" \
       'https://rozakos.eu/stocks/api/v1/stocks?symbols=AMD'
  ```
- **`/settings` not reachable**: the IP is printed at boot and on the settings
  info screen on-device. The device must be on the same LAN as your browser.
  The page is streamed to the client in chunks, so it no longer needs a large
  contiguous buffer and no longer returns `503 busy` on a fragmented heap.
  If the device stops answering entirely while WiFi
  is up, the net task's transport watchdog reboots it automatically after
  ~5 fetch cycles with no HTTP responses (lwIP can wedge its TCP stack after
  a burst of connections; a reboot is the only reliable unwedge).
- **Letters instead of icons**: the server has no icon for that stock yet
  (`"logo": null` in `/stocks`), or the download failed: look for `[icon]` in the
  serial log. It is tried again with every refresh.
- **Restarts or freezes**: `http://<ip>/api/health` shows the version, how long
  the board runs, why it last restarted, and how much memory and stack is left.
  With a web password set, log in first.
- **`SSL - Memory allocation failed` on every fetch**: the heap has no
  contiguous block for the TLS buffers. Check the per-cycle
  `[heap] pre-fetch free=... largest=...` serial line; `largest` must stay
  well above ~17 KB. If this appears on an unprovisioned boot it's expected —
  BLE provisioning owns the RAM until setup completes and the device reboots.
- **Out-of-memory at link time after adding fonts**: fonts belong in flash
  (`const`). The display buffer (`LINES` in `src/display/lvgl_bridge.cpp`) is the
  largest static block, 10 KB.
