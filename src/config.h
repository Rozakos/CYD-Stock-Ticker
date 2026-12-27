#pragma once

#include <cstdint>

namespace cfg {

// Self-hosted yfinance proxy at rozakos.eu. Bearer-token auth; Cloudflare
// bot-fight blocks empty/default User-Agents, so requests MUST send a
// non-empty UA — see API_USER_AGENT.
inline constexpr const char* API_BASE       = "https://rozakos.eu/stocks/api/v1";
inline constexpr const char* API_USER_AGENT = "CYD-Stock-Ticker/1.0 (ESP32)";
inline constexpr bool API_TLS_VERIFY        = true;
// Eastern European time with DST: UTC+2 winter, UTC+3 summer.
inline constexpr const char* TIME_TZ        = "EET-2EEST,M3.5.0/3,M10.5.0/4";

inline constexpr const char* DEFAULT_SYMBOLS =
    "AAPL,MSFT,NVDA,TSLA";   // 4 fits the screen without auto-scroll

inline constexpr uint32_t DEFAULT_REFRESH_SECONDS = 20;
inline constexpr uint32_t MIN_REFRESH_SECONDS     = 15;

inline constexpr const char* SETTINGS_PATH = "/settings.json";

// Reported over BLE device-info (and useful for any future about screen).
inline constexpr const char* FW_VERSION = "1.2.0";

// How long BLE stays advertising after boot (or a "setup" action) so a phone
// can (re)provision even when the device already has valid WiFi creds. Once
// this window closes AND WiFi is connected AND no app is attached, the BLE
// stack is torn down to return its RAM to the ticker. While unprovisioned the
// device advertises regardless of this window.
inline constexpr uint32_t BLE_SETUP_WINDOW_MS = 180000;  // 3 minutes

inline constexpr uint16_t SCREEN_W = 320;
inline constexpr uint16_t SCREEN_H = 240;

inline constexpr uint16_t HISTORY_POINTS   = 60;   // of a chart
inline constexpr uint16_t SPARKLINE_POINTS = 10;   // of the small curve in the list

}  // namespace cfg
