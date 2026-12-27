#pragma once

// Copy this file to src/secrets.h and fill in real values.
// src/secrets.h is gitignored.

// Leave empty to choose the network on the first start: QR code on the screen,
// or the Rozakos Home app over Bluetooth. The release builds are made this way.
inline constexpr const char* WIFI_SSID = "";
inline constexpr const char* WIFI_PASS = "";

// Seed bearer token for the self-hosted stock API. Used only on first boot
// if no /settings.json exists in LittleFS. After first boot the runtime token
// in LittleFS takes over — manage it via the /settings web UI. Blank this
// string for a token-free firmware image after you've provisioned the device
// once.
inline constexpr const char* API_TOKEN_SEED = "";
