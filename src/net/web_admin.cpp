#include "web_admin.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <AsyncJson.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>
#include <esp_random.h>
#include <esp_system.h>
#include <freertos/task.h>
#include <math.h>

#include <memory>

#include "../config.h"
#include "../power/battery.h"
#include "../settings/settings_store.h"
#include "../ui/brand_data.h"
#include "../util/battery_math.h"
#include "../util/price_text.h"
#include "../util/web_auth.h"
#include "../util/web_checks.h"
#include "device_identity.h"
#include "quote_store.h"
#include "web_admin_page.h"

namespace {

using web_admin_page::PageModel;
using webcheck::kMaxSymbols;

constexpr const char* kCookie = "cyd_s";

AsyncWebServer  g_server(80);
SettingsStore*  g_settings = nullptr;
QuoteStore*     g_quotes   = nullptr;
// Both are only touched from the server's task.
webauth::Sessions g_sessions;
webauth::Lockout  g_lockout;

// The last removed stock, for Undo. One slot; gone after a restart.
struct Removed {
  String symbol;
  size_t index = 0;
  size_t size  = 0;   // list length before it was removed
} g_removed;

String header_value(AsyncWebServerRequest* req, const char* name) {
  return req->hasHeader(name) ? req->getHeader(name)->value() : String();
}

String form_value(AsyncWebServerRequest* req, const char* name) {
  return req->hasParam(name, true) ? req->getParam(name, true)->value() : String();
}

bool same_site(AsyncWebServerRequest* req) {
  return webcheck::change_allowed(header_value(req, "Origin").c_str(), req->host().c_str(),
                                  header_value(req, "Sec-Fetch-Site").c_str());
}

bool session_token(AsyncWebServerRequest* req, char (&out)[webauth::kTokenChars + 1]) {
  return webcheck::cookie_value(header_value(req, "Cookie").c_str(), kCookie, out, sizeof(out));
}

// True when no password is set, or this browser has logged in.
bool logged_in(AsyncWebServerRequest* req) {
  if (g_settings->webPassword().length() == 0) return true;
  char token[webauth::kTokenChars + 1];
  return session_token(req, token) && g_sessions.contains(token);
}

void send_json(AsyncWebServerRequest* req, int code, JsonDocument& doc) {
  String out;
  serializeJson(doc, out);
  req->send(code, "application/json", out);
}

void send_error(AsyncWebServerRequest* req, int code, const char* message) {
  JsonDocument d;
  d["error"] = message;
  send_json(req, code, d);
}

const char* session_name(Session s) {
  switch (s) {
    case Session::Pre:     return "PRE";
    case Session::Regular: return "REGULAR";
    case Session::Post:    return "POST";
    case Session::Closed:  return "CLOSED";
    default:               return nullptr;
  }
}

const char* reset_name() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "power on";
    case ESP_RST_SW:       return "restart";
    case ESP_RST_PANIC:    return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "watchdog";
    case ESP_RST_BROWNOUT: return "low voltage";
    default:               return "other";
  }
}

// Back to the page after a form, with a message code (and symbol) to show.
void redirect(AsyncWebServerRequest* req, const char* message = nullptr,
              const String& symbol = String(), const char* cookie = nullptr) {
  String to = "/settings";
  if (message) {
    to += "?m=";
    to += message;
    // Only checked symbols get here: nothing needs escaping apart from ^.
    String safe;
    for (size_t i = 0; i < symbol.length(); ++i) {
      if (symbol[i] == '^') safe += "%5E";
      else safe += symbol[i];
    }
    if (safe.length()) {
      to += "&s=";
      to += safe;
    }
    // Come back to the place on the page where it happened.
    if (const auto* m = web_admin_page::find_message(message)) {
      if (m->where == 'a' || (m->where == 'r' && !safe.length())) to += "#add";
      else if (m->where == 'r') { to += "#s-"; to += safe; }
      else if (m->where == 'u') to += "#undo";
      else if (m->where == 'd') to += "#data";
      else if (m->where == 'p') to += "#power";
      else                      to += "#pw";
    }
  }
  AsyncWebServerResponse* response = req->beginResponse(303, "text/plain", "");
  response->addHeader("Location", to.c_str());
  if (cookie) {
    String c = String(kCookie) + "=" + cookie + "; Path=/; HttpOnly; SameSite=Strict";
    if (!*cookie) c += "; Max-Age=0";
    response->addHeader("Set-Cookie", c.c_str());
  }
  req->send(response);
}

void save_symbols(const std::vector<String>& syms) {
  g_settings->update(g_settings->apiKey(),
                     g_settings->refreshSeconds(),
                     web_admin_page::symbols_csv(syms));
}

// Feeds a page into AsyncTCP's own chunk buffer, so rendering it needs no
// large contiguous allocation at all.
//
// This replaces a single pre-sized 10 KB response buffer guarded by a 12 KB
// max-alloc floor. That floor was unmeetable in practice: once the list rows
// and logo cache are resident the largest free block idles ~13-17 KB and dips
// to ~9 KB after a few stock taps, so the page 503'd ("busy — refresh in a
// moment") and, worse, tried to buy room by dropping the persistent TLS
// session. That drop is a gamble — the handshake needs ~33-35 KB contiguous
// to come back, which mid-run is usually just out of reach, and when it loses
// quotes and history die until the dead-fetch watchdog reboots the device.
// Chunking removes the need for the buffer, the floor and the gamble at once.
//
// The page writers are linear, not resumable, so each chunk re-runs one from
// the top and discards the bytes already sent. That is O(n^2) in page size —
// but it is a handful of re-renders of string literals on a 240 MHz core, and
// it costs no heap. The content comes from a PageModel copied once per request,
// so a change made between two chunks cannot garble the page.
class ChunkWriter {
 public:
  ChunkWriter(uint8_t* out, size_t cap, size_t skip)
      : out_(out), cap_(cap), skip_(skip) {}

  // The three shapes the page writers use. On ESP32 flash is memory-mapped,
  // so PROGMEM literals and F() strings are plain reads.
  void print(const char* s)                { write(s, strlen(s)); }
  void print(const String& s)              { write(s.c_str(), s.length()); }
  void print(const __FlashStringHelper* s) {
    const char* p = reinterpret_cast<const char*>(s);
    write(p, strlen(p));
  }

  size_t produced() const { return produced_; }

 private:
  void write(const char* data, size_t len) {
    size_t off = 0;
    if (seen_ < skip_) {                   // still before this chunk's window
      size_t drop = skip_ - seen_;
      if (drop >= len) { seen_ += len; return; }
      off = drop;
    }
    if (produced_ < cap_) {                // room left in the chunk
      size_t n = len - off;
      if (n > cap_ - produced_) n = cap_ - produced_;
      memcpy(out_ + produced_, data + off, n);
      produced_ += n;
    }
    seen_ += len;                          // keep counting past a full chunk
  }

  uint8_t* out_;
  size_t   cap_;
  size_t   skip_;
  size_t   produced_ = 0;   // bytes copied into this chunk
  size_t   seen_     = 0;   // bytes the page writer has generated so far
};

void send_page(AsyncWebServerRequest* req, bool login, const char* message = nullptr) {
  auto model = std::make_shared<PageModel>();
  if (!login) {
    web_admin_page::load_model(*model, *g_settings);
    if (model->power.battery) {
      const battery::State b = battery::state(model->power.batteryCal);
      model->batteryValid   = b.valid;
      model->batteryLow     = b.low;
      model->batteryPercent = b.percent;
      model->batteryMv      = b.mv;
    }
  }
  // Only fixed codes and checked symbols from the address reach the page.
  if (message) {
    model->message = message;
  } else if (req->hasParam("m")) {
    model->message = req->getParam("m")->value();
    const String s = req->hasParam("s") ? req->getParam("s")->value() : String();
    if (webcheck::valid_symbol(s.c_str())) model->messageSymbol = s;
    if (model->messageSymbol.length() && model->messageSymbol == g_removed.symbol) {
      model->undoIndex = (int)g_removed.index;
    }
  }
  // `index` is how much of the body has already gone out, which is exactly
  // the offset this chunk starts at. Returning 0 ends the response, which
  // happens naturally once the cursor runs past the end of the page.
  AsyncWebServerResponse* response = req->beginChunkedResponse(
      "text/html; charset=utf-8",
      [model, login](uint8_t* buffer, size_t maxLen, size_t index) -> size_t {
        if (!buffer || maxLen == 0) return RESPONSE_TRY_AGAIN;
        ChunkWriter w(buffer, maxLen, index);
        if (login) web_admin_page::write_login_page(w, *model);
        else       web_admin_page::write_settings_page(w, *model);
        return w.produced();
      });
  if (login) response->setCode(401);
  response->addHeader("Cache-Control", "no-store");
  response->addHeader("X-Frame-Options", "DENY");   // no clickjacking
  req->send(response);
}

// Sent straight from flash, cached by the browser for good (?v= in the URL).
void send_image(AsyncWebServerRequest* req, const uint8_t* data, size_t len) {
  AsyncWebServerResponse* response = req->beginResponse(200, "image/png", data, len);
  response->addHeader("Cache-Control", "public, max-age=31536000, immutable");
  req->send(response);
}

// Guard of every form post. False means the answer has been sent.
bool may_change(AsyncWebServerRequest* req) {
  if (!same_site(req)) {
    req->send(403, "text/plain", "Refused: open the ticker's own page and try again.");
    return false;
  }
  if (!logged_in(req)) {
    redirect(req);   // shows the login page
    return false;
  }
  return true;
}

void new_session(char (&token)[webauth::kTokenChars + 1]) {
  uint8_t random[webauth::kTokenBytes];
  esp_fill_random(random, sizeof(random));
  g_sessions.add(random, token);
}

// Checks a typed password against the stored record, counting wrong tries.
// Returns nullptr, or the message code to show.
const char* check_password(const String& record, const String& typed) {
  if (g_lockout.locked(millis())) return "locked";
  if (!webauth::verify(record.c_str(), typed.c_str())) {
    g_lockout.failed(millis());
    return "pwwrong";
  }
  g_lockout.succeeded();
  return nullptr;
}

void handle_password(AsyncWebServerRequest* req) {
  if (!may_change(req)) return;
  const String record = g_settings->webPassword();
  if (record.length()) {
    if (const char* error = check_password(record, form_value(req, "current"))) {
      redirect(req, error);
      return;
    }
  }
  if (form_value(req, "action") == "remove") {
    g_sessions.clear();
    g_settings->setWebPassword("");
    redirect(req, "pwremoved", String(), "");
    return;
  }
  const String next = form_value(req, "new");
  if (!webauth::password_length_ok(next.c_str())) { redirect(req, "pwshort"); return; }
  if (next != form_value(req, "repeat"))          { redirect(req, "pwmatch"); return; }

  uint8_t salt[webauth::kSaltBytes];
  esp_fill_random(salt, sizeof(salt));
  char fresh[webauth::kRecordSize];
  webauth::make_record(next.c_str(), salt, fresh);
  g_settings->setWebPassword(fresh);
  // Everyone else has to log in again; this browser stays in.
  g_sessions.clear();
  char token[webauth::kTokenChars + 1];
  new_session(token);
  redirect(req, "pwset", String(), token);
}

void handle_power(AsyncWebServerRequest* req) {
  if (!may_change(req)) return;
  PowerSettings p = g_settings->power();
  const bool was_on = p.battery;
  p.battery = req->hasParam("bat", true);

  const String after = form_value(req, "dim_s");
  const String level = form_value(req, "dim_level");
  long a = p.dimAfter, l = p.dimLevel;
  if ((after.length() && !webcheck::parse_refresh(after.c_str(), -1, 3600, a)) ||
      (level.length() && !webcheck::parse_refresh(level.c_str(), 0, 100, l))) {
    redirect(req, "badpower");
    return;
  }
  p.dimAfter = (int)a;
  p.dimLevel = (int)l;

  const char* message = "powersaved";
  String volts = form_value(req, "cal_v");
  volts.trim();
  if (volts.length()) {
    float v = 0;
    const int raw = was_on ? battery::raw_mv() : 0;
    if (!webcheck::parse_decimal(volts.c_str(), v)) message = "calbad";
    else if (v == 0.0f)                             p.batteryCal = 1000;
    else if (raw == 0)                              message = "calnone";
    else if (!batt::calibration(v, raw, p.batteryCal)) message = "calbad";
  }
  g_settings->setPower(p);
  redirect(req, message);
}

}  // namespace

namespace web_admin {

void begin(SettingsStore* settings, QuoteStore* quotes) {
  g_settings = settings;
  g_quotes   = quotes;

  g_server.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    redirect(req);
  });

  g_server.on("/settings", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_page(req, !logged_in(req));
  });

  g_server.on("/logo.png", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_image(req, brand::LOGO_PNG, brand::LOGO_PNG_LEN);
  });
  g_server.on("/favicon.png", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_image(req, brand::FAVICON_PNG, brand::FAVICON_PNG_LEN);
  });

  g_server.on("/login", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!same_site(req)) {
      req->send(403, "text/plain", "Refused: open the ticker's own page and try again.");
      return;
    }
    const String record = g_settings->webPassword();
    if (record.length() == 0) { redirect(req); return; }
    if (const char* error = check_password(record, form_value(req, "password"))) {
      send_page(req, true, error);
      return;
    }
    char token[webauth::kTokenChars + 1];
    new_session(token);
    redirect(req, nullptr, String(), token);
  });

  g_server.on("/logout", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!may_change(req)) return;
    char token[webauth::kTokenChars + 1];
    if (session_token(req, token)) g_sessions.remove(token);
    redirect(req, nullptr, String(), "");
  });

  g_server.on("/password", HTTP_POST, handle_password);
  g_server.on("/power", HTTP_POST, handle_power);

  g_server.on("/settings", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!may_change(req)) return;
    String api = form_value(req, "api_key");
    api.trim();
    // The page never shows the token, so a blank field means "unchanged".
    if (api.length() == 0) api = g_settings->apiKey();
    else if (api == "-")   api = "";
    long refresh = 0;
    if (!webcheck::parse_refresh(form_value(req, "refresh_s").c_str(),
                                 cfg::MIN_REFRESH_SECONDS, 3600, refresh)) {
      redirect(req, "badrefresh");
      return;
    }
    g_settings->update(api, (uint32_t)refresh, web_admin_page::symbols_csv(*g_settings));
    redirect(req, "saved");
  });

  g_server.on("/add", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!may_change(req)) return;
    String sym = form_value(req, "symbol");
    sym.trim();
    sym.toUpperCase();
    if (!webcheck::valid_symbol(sym.c_str())) { redirect(req, "badsym"); return; }
    auto syms = g_settings->symbols();
    for (const auto& existing : syms) {
      if (existing == sym) { redirect(req, "dup", sym); return; }
    }
    if (syms.size() >= kMaxSymbols) { redirect(req, "full"); return; }
    syms.push_back(sym);
    save_symbols(syms);
    redirect(req, "added", sym);
  });

  g_server.on("/shares", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!may_change(req)) return;
    String sym = form_value(req, "symbol");
    String qty = form_value(req, "qty");
    sym.trim();
    qty.trim();
    float value = 0.0f;   // empty or 0 clears the holding
    if (!webcheck::valid_symbol(sym.c_str())) { redirect(req, "badsym"); return; }
    if (qty.length() && !webcheck::parse_decimal(qty.c_str(), value)) {
      redirect(req, "badqty", sym);
      return;
    }
    g_settings->setShares(sym, value);
    redirect(req, "shares", sym);
  });

  // By symbol, not by position: the list may have been reordered since the
  // page was drawn. Holdings are keyed by symbol and stay as they are.
  g_server.on("/move", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!may_change(req)) return;
    const String sym = form_value(req, "symbol");
    auto syms = g_settings->symbols();
    if (webcheck::move_item(syms, sym, form_value(req, "dir") == "up" ? -1 : 1)) {
      save_symbols(syms);
    }
    redirect(req, "moved", webcheck::valid_symbol(sym.c_str()) ? sym : String());
  });

  g_server.on("/delete", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!may_change(req)) return;
    const String sym = form_value(req, "symbol");
    auto syms = g_settings->symbols();
    for (size_t i = 0; i < syms.size(); ++i) {
      if (syms[i] != sym) continue;
      g_removed.symbol = sym;
      g_removed.index  = i;
      g_removed.size   = syms.size();
      syms.erase(syms.begin() + i);
      save_symbols(syms);
      redirect(req, "removed", webcheck::valid_symbol(sym.c_str()) ? sym : String());
      return;
    }
    redirect(req);
  });

  // Puts the last removed stock back in its place. Its shares were never
  // dropped (they are stored by symbol).
  g_server.on("/undo", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!may_change(req)) return;
    const String sym = g_removed.symbol;
    auto syms = g_settings->symbols();
    bool present = false;
    for (const auto& s : syms) present = present || s == sym;
    if (!sym.length() || present) { redirect(req); return; }
    // Something else was added meanwhile: the limit holds.
    const size_t cap = g_removed.size > kMaxSymbols ? g_removed.size : kMaxSymbols;
    if (syms.size() + 1 > cap) { redirect(req, "full"); return; }
    const size_t at = g_removed.index < syms.size() ? g_removed.index : syms.size();
    syms.insert(syms.begin() + at, sym);
    save_symbols(syms);
    g_removed.symbol = "";
    redirect(req, "restored", webcheck::valid_symbol(sym.c_str()) ? sym : String());
  });

  // Machine-readable identity for the Rozakos Home app's LAN discovery
  // (mDNS confirm + subnet-scan probe). Always open. Contract:
  // Keep these fields in sync with the Rozakos Home app.
  g_server.on("/api/device-info", HTTP_GET, [](AsyncWebServerRequest* req) {
    JsonDocument d;
    d["id"]        = device_identity::deviceId();
    d["name"]      = "CYD Stock Ticker";
    d["type"]      = "cyd_stock_ticker";
    d["fw"]        = cfg::FW_VERSION;
    d["mac"]       = device_identity::macString();
    d["webUiPath"] = "/settings";
    d["password"]  = g_settings->webPassword().length() > 0;
    JsonArray caps = d["capabilities"].to<JsonArray>();
    caps.add("web_ui");
    caps.add("settings");
    caps.add("settings_api");
    if (g_quotes) caps.add("state");
    send_json(req, 200, d);
  });

  // Live watchlist as shown on the display, so open like the screen itself.
  // Small on purpose (~60 B/symbol).
  g_server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!g_quotes) { send_error(req, 404, "no live state"); return; }
    JsonDocument d;
    JsonArray arr = d["quotes"].to<JsonArray>();
    Session session = Session::Unknown;
    g_quotes->read([&](const std::vector<Quote>& quotes) {
      auto number = [](float v, int decimals) { return serialized(String(v, decimals)); };
      for (const Quote& q : quotes) {
        JsonObject o = arr.add<JsonObject>();
        o["symbol"] = q.symbol;
        if (!isnan(q.last))      o["price"]      = number(q.last, util::price_decimals(q.last));
        else                     o["price"]      = nullptr;
        if (!isnan(q.changePct)) o["change_pct"] = number(q.changePct, 2);
        else                     o["change_pct"] = nullptr;
        o["fresh"] = q.fresh;
        if (q.extended()) {
          o["ext_price"] = number(q.extPrice, util::price_decimals(q.extPrice));
          if (!isnan(q.extChangePct)) o["ext_change_pct"] = number(q.extChangePct, 2);
        }
        if (q.session != Session::Unknown) session = q.session;
      }
    });
    if (const char* name = session_name(session)) d["market_state"] = name;
    const time_t updated = g_quotes->lastUpdate();
    const time_t now = time(nullptr);
    d["updated"] = (long long)updated;
    // For the web page: seconds since the last refresh, by the board's own
    // clock, so the browser's clock does not matter.
    if (updated == 0)                  d["age"] = nullptr;
    else if (now >= updated)           d["age"] = (long)(now - updated);
    else                               d["age"] = 0;
    d["refresh_s"] = g_settings->refreshSeconds();
    const String problem = g_quotes->problem();
    if (problem.length()) d["problem"] = problem;
    const PowerSettings p = g_settings->power();
    if (p.battery) {
      const battery::State b = battery::state(p.batteryCal);
      JsonObject o = d["battery"].to<JsonObject>();
      if (b.valid) o["percent"] = b.percent;
      else         o["percent"] = nullptr;
      o["low"] = b.valid && b.low;
    }
    send_json(req, 200, d);
  });

  // How the board is doing, to look at after a change or when it misbehaves.
  // Bytes throughout; "stack_left" is what each task never touched.
  g_server.on("/api/health", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!logged_in(req)) {
      send_error(req, 401, "A password is set. Log in on the ticker's web page.");
      return;
    }
    JsonDocument d;
    d["fw"]       = cfg::FW_VERSION;
    d["uptime_s"] = millis() / 1000;
    d["reset"]    = reset_name();
    d["rssi"]     = WiFi.RSSI();
    JsonObject heap = d["heap"].to<JsonObject>();
    heap["free"]    = ESP.getFreeHeap();
    heap["largest"] = ESP.getMaxAllocHeap();
    heap["lowest"]  = ESP.getMinFreeHeap();
    JsonObject stack = d["stack_left"].to<JsonObject>();
    for (const char* task : {"ui", "net", "async_tcp"}) {
      stack[task] = uxTaskGetStackHighWaterMark(xTaskGetHandle(task));
    }
    send_json(req, 200, d);
  });

  // JSON settings for the app's native watchlist editor. The API token is
  // write-only here as on the web page: it is never returned.
  g_server.on("/api/settings", HTTP_GET, [](AsyncWebServerRequest* req) {
    JsonDocument d;
    JsonArray arr = d["symbols"].to<JsonArray>();
    for (const auto& sym : g_settings->symbols()) arr.add(sym);
    d["refresh_s"]   = g_settings->refreshSeconds();
    d["max_symbols"] = kMaxSymbols;
    d["has_api_key"] = g_settings->apiKey().length() > 0;
    send_json(req, 200, d);
  });

  // POST {"symbols":["AAPL","NVDA"],"refresh_s":60,"api_key":"..."} -- every
  // field optional; symbols replace the watchlist in the given order.
  auto* post_settings = new AsyncCallbackJsonWebHandler(
      "/api/settings", [](AsyncWebServerRequest* req, JsonVariant& body) {
        if (!same_site(req)) { send_error(req, 403, "refused: not from this device's page"); return; }
        if (!logged_in(req)) {
          // The app shows this text as it is.
          send_error(req, 401, "A password is set. Change settings on the ticker's web page.");
          return;
        }
        if (!body.is<JsonObject>()) { send_error(req, 400, "expected a JSON object"); return; }
        JsonObject in = body.as<JsonObject>();

        const std::vector<String> current = g_settings->symbols();
        std::vector<String> symbols = current;
        if (in["symbols"].is<JsonArray>()) {
          symbols.clear();
          for (JsonVariant v : in["symbols"].as<JsonArray>()) {
            String sym = v.as<String>();
            sym.trim();
            sym.toUpperCase();
            if (!webcheck::valid_symbol(sym.c_str())) { send_error(req, 400, "invalid symbol"); return; }
            bool dup = false;
            for (const auto& e : symbols) dup = dup || e == sym;
            if (!dup) symbols.push_back(sym);
          }
          if (symbols.empty()) { send_error(req, 400, "keep at least one symbol"); return; }
          if (!webcheck::list_allowed(current, symbols)) { send_error(req, 400, "too many symbols"); return; }
        }

        uint32_t refresh = g_settings->refreshSeconds();
        if (!in["refresh_s"].isNull()) {
          long r = in["refresh_s"] | -1L;
          if (r < (long)cfg::MIN_REFRESH_SECONDS || r > 3600) {
            send_error(req, 400, "refresh_s must be 15..3600");
            return;
          }
          refresh = (uint32_t)r;
        }

        String api = g_settings->apiKey();
        if (in["api_key"].is<const char*>()) {
          api = in["api_key"].as<String>();
          api.trim();
        }

        g_settings->update(api, refresh, web_admin_page::symbols_csv(symbols));
        JsonDocument d;
        d["ok"] = true;
        send_json(req, 200, d);
      });
  post_settings->setMethod(HTTP_POST);
  post_settings->setMaxContentLength(1024);
  g_server.addHandler(post_settings);

  g_server.onNotFound([](AsyncWebServerRequest* req) {
    req->send(404, "text/plain", "not found");
  });

  g_server.begin();
}

}  // namespace web_admin
