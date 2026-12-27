#include "quote_fetcher.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <mbedtls/x509.h>

#include <time.h>
#include <algorithm>
#include <vector>

#include "../config.h"
#include "../settings/settings_store.h"
#include "icon_store.h"
#include "quote_store.h"
#include "tls_ca_cert.h"

namespace {

WiFiClientSecure g_apiClient;
HTTPClient g_apiHttp;
bool g_apiTransportReady = false;
size_t g_rootCa = 0;            // index into API_ROOT_CAS currently trusted
bool g_certRejected = false;    // last connect failed on certificate checks

void prepareApiTransport() {
  if (g_apiTransportReady) return;
  if (cfg::API_TLS_VERIFY) {
    uint32_t started = millis();
    while (time(nullptr) < 1704067200 && millis() - started < 10000) {
      vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (time(nullptr) < 1704067200) {
      log_w("[tls] clock not synchronized; certificate validation may fail");
    }
    g_apiClient.setCACert(API_ROOT_CAS[g_rootCa].pem);
    log_i("[tls] trusting %s; verification required", API_ROOT_CAS[g_rootCa].name);
  } else {
    g_apiClient.setInsecure();
    log_w("[tls] certificate verification disabled");
  }
  g_apiClient.setHandshakeTimeout(15);   // seconds; the default is two minutes
  g_apiHttp.setTimeout(10000);
  g_apiHttp.setReuse(true);
  g_apiHttp.setUserAgent(cfg::API_USER_AGENT);
  g_apiTransportReady = true;
}

void finishApiRequest() {
  // Clears per-request state while reuse keeps the underlying TLS socket open.
  g_apiHttp.end();
}

void abortApiRequest() {
  g_apiHttp.setReuse(false);
  g_apiHttp.end();
  g_apiClient.stop();
  g_apiHttp.setReuse(true);
}

// The body of the current reply, read through a small buffer (the TLS client
// makes several calls per read()). It never reads past Content-Length: that is
// what lets the next request use the same connection.
class Body {
 public:
  Body() : _known(g_apiHttp.getSize() >= 0),
           _left(_known ? g_apiHttp.getSize() : 0) {}

  bool   known() const { return _known; }
  size_t left() const { return _left + _have - _at; }

  // The two calls ArduinoJson makes on a custom reader.
  int read() { return (_at < _have || fill(kIdleMs)) ? _buf[_at++] : -1; }
  size_t readBytes(char* out, size_t n) {
    size_t got = 0;
    while (got < n && (_at < _have || fill(kIdleMs))) {
      const size_t take = std::min(n - got, _have - _at);
      memcpy(out + got, _buf + _at, take);
      _at += take;
      got += take;
    }
    return got;
  }

  // Reads on until `text` has gone by. False when the reply ends first.
  bool skip_past(const char* text) {
    const char* at = text;
    for (int c; *at && (c = read()) >= 0;) at = c == *at ? at + 1 : (c == *text ? text + 1 : text);
    return !*at;
  }

  // Ends the request. Whatever is left unread is thrown away so the connection
  // stays usable: a new TLS session costs two seconds and ~35 KB in one piece.
  void finish() {
    bool clean = _known && _left <= kDrainMax;
    while (clean && _left) clean = fill(kDrainIdleMs);
    if (clean) finishApiRequest();
    else       abortApiRequest();
  }

 private:
  static constexpr uint32_t kIdleMs      = 10000;
  static constexpr uint32_t kDrainIdleMs = 2000;
  static constexpr size_t   kDrainMax    = 32768;

  bool fill(uint32_t idleMs) {
    const uint32_t started = millis();
    while (_left && millis() - started < idleMs) {
      const int ready = g_apiClient.available();
      if (ready > 0) {
        const int got = g_apiClient.read(_buf, std::min({(size_t)ready, _left, sizeof(_buf)}));
        if (got <= 0) return false;
        _left -= got;
        _have = got;
        _at   = 0;
        return true;
      }
      if (!g_apiClient.connected()) return false;
      vTaskDelay(pdMS_TO_TICKS(2));
    }
    return false;
  }

  bool    _known;                 // the reply has a Content-Length
  size_t  _left;                  // bytes still on the connection
  size_t  _have = 0, _at = 0;
  uint8_t _buf[128];
};

// Set whenever any request in the current fetch cycle gets a real HTTP
// status back; cleared at the top of fetchQuotes. See header.
bool g_sawHttpResponse = false;

// True when the last connect failed because the server's certificate does not
// chain to the root we trust. lastError() keeps its old value when the name
// lookup fails, so rule that out first.
bool certificateRejected(const String& url) {
  if (!cfg::API_TLS_VERIFY) return false;
  int from = url.indexOf("//") + 2;
  String host = url.substring(from, url.indexOf('/', from));
  IPAddress ip;
  if (!WiFi.hostByName(host.c_str(), ip)) return false;
  char text[8];
  return g_apiClient.lastError(text, sizeof(text)) == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
}

int startApiGet(const String& url, const String& token) {
  prepareApiTransport();

  size_t rootsTried = 0;
  bool staleRetried = false;
  for (;;) {
    bool reused = g_apiClient.connected();
    if (!g_apiHttp.begin(g_apiClient, url)) {
      log_w("[http] begin failed: %s", url.c_str());
      return HTTPC_ERROR_CONNECTION_REFUSED;
    }

    // This core disables reuse in HTTP/1.0 mode. The API returns
    // Content-Length for identity encoding, so HTTP/1.1 is safe here.
    g_apiHttp.useHTTP10(false);
    g_apiHttp.setReuse(true);
    g_apiHttp.addHeader("Accept-Encoding", "identity");
    if (token.length()) {
      g_apiHttp.addHeader("Authorization", String("Bearer ") + token);
    }

    uint32_t started = millis();
    int code = g_apiHttp.GET();
    log_i("[http] %s %s -> %d in %ums", reused ? "reuse" : "connect",
          url.c_str(), code, (unsigned)(millis() - started));
    if (code > 0) {
      g_sawHttpResponse = true;   // server reachable (any status)
      g_certRejected = false;
    }
    if (code >= 0) {
      if (!reused) {
        log_i("[tls] connected heap free=%u maxblk=%u",
              (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
      }
      return code;
    }

    if (reused) {
      if (staleRetried) return code;
      staleRetried = true;
      log_w("[http] stale keep-alive (%d), reconnecting once", code);
      abortApiRequest();
      continue;
    }

    g_certRejected = certificateRejected(url);
    if (g_certRejected) g_sawHttpResponse = true;   // server reached: a reboot cannot help
    if (!g_certRejected || ++rootsTried >= API_ROOT_CA_COUNT) return code;
    log_w("[tls] certificate not signed under %s", API_ROOT_CAS[g_rootCa].name);
    abortApiRequest();
    g_rootCa = (g_rootCa + 1) % API_ROOT_CA_COUNT;
    g_apiClient.setCACert(API_ROOT_CAS[g_rootCa].pem);
  }
}

// Why the last reply was unusable although the server answered 200.
bool g_outOfMemory = false;

bool parsed(DeserializationError err) {
  if (!err) return true;
  log_w("json parse: %s", err.c_str());
  g_outOfMemory = err == DeserializationError::NoMemory;
  return false;
}

// Sends a GET and hands the body of a good reply to `use`. Returns the HTTP
// status, or a negative number when there was no answer.
template <typename F>
int api_get(const String& url, const String& token, F use) {
  g_outOfMemory = false;
  const int code = startApiGet(url, token);
  if (code < 0) {
    abortApiRequest();
  } else {
    Body body;
    if (code == 200 && body.known()) use(body);
    body.finish();
  }
  if (code != 200) log_w("HTTP %d %s", code, url.c_str());
  return code;
}

// market_state says which price outside regular hours applies: PRE has
// pre_market, POST and CLOSED have post_market, REGULAR neither. An API that
// does not send it leaves the session to be told from the prices.
void read_session(JsonDocument& item, Quote& q) {
  const char* state = item["market_state"] | "";
  const float pre   = item["pre_market"]  | NAN;
  const float post  = item["post_market"] | NAN;
  if      (!strcmp(state, "PRE"))     q.session = Session::Pre;
  else if (!strcmp(state, "REGULAR")) q.session = Session::Regular;
  else if (!strcmp(state, "POST"))    q.session = Session::Post;
  else if (!strcmp(state, "CLOSED"))  q.session = Session::Closed;
  else if (!isnan(pre))               q.session = Session::Pre;
  else if (!isnan(post))              q.session = Session::Post;

  if (q.session == Session::Pre) {
    q.extPrice     = pre;
    q.extChangePct = item["pre_market_change_pct"] | NAN;
  } else if (q.session == Session::Post || q.session == Session::Closed) {
    q.extPrice     = post;
    q.extChangePct = item["post_market_change_pct"] | NAN;
  }
}

Quote read_quote(JsonDocument& item) {
  Quote q;
  q.symbol = item["symbol"] | "";
  q.symbol.toUpperCase();
  q.last      = item["last"]       | NAN;
  q.changePct = item["change_pct"] | NAN;
  q.fresh     = !isnan(q.last) && !isnan(q.changePct);
  q.icon      = strtoul(item["logo"] | "", nullptr, 16);
  JsonArrayConst closes = item["closes"];
  size_t skip = closes.size() > cfg::SPARKLINE_POINTS ? closes.size() - cfg::SPARKLINE_POINTS : 0;
  for (JsonVariantConst v : closes) {
    const float c = v | NAN;
    if (skip)       --skip;                                // keep the newest
    else if (c > 0) q.closes[q.closeCount++] = c;          // false for NAN
  }
  read_session(item, q);
  return q;
}

}  // namespace

namespace fetcher {

void releaseApiConnection() {
  if (!g_apiClient.connected()) return;
  log_i("[http] releasing persistent connection (heap recovery)");
  abortApiRequest();
}

bool sawHttpResponseThisCycle() { return g_sawHttpResponse; }

// GET /stocks?symbols=A,B -> { quotes: [{symbol,last,change_pct,closes}, ...] }
bool fetchQuotes(SettingsStore& settings, QuoteStore& store) {
  const auto syms = settings.symbols();
  store.setSymbols(syms);
  if (syms.empty()) return false;
  const String token = settings.apiKey();
  if (!token.length()) {
    log_w("no api token configured");
    store.setProblem("no API token");
    return false;
  }

  log_i("[heap] pre-fetch free=%u largest=%u",
        (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  g_sawHttpResponse = false;   // per-cycle transport-liveness signal

  JsonDocument filter;
  for (const char* key : {"symbol", "last", "change_pct", "closes", "logo", "market_state",
                          "pre_market", "pre_market_change_pct",
                          "post_market", "post_market_change_pct"}) {
    filter[key] = true;
  }

  int lastCode = 0;
  bool gotAny = false;
  static constexpr size_t kBatchMaxSymbols = 16;
  for (size_t first = 0; first < syms.size(); first += kBatchMaxSymbols) {
    String url = String(cfg::API_BASE) + "/stocks?symbols=";
    for (size_t i = first; i < std::min(first + kBatchMaxSymbols, syms.size()); ++i) {
      if (i > first) url += ',';
      url += syms[i];
    }
    lastCode = api_get(url, token, [&](Body& body) {
      // One quote at a time: a document with all of them is the largest thing
      // this board would ever allocate next to the TLS connection.
      if (!body.skip_past("\"quotes\"") || !body.skip_past("[")) return;
      JsonDocument item;
      do {
        if (!parsed(deserializeJson(item, body, DeserializationOption::Filter(filter)))) return;
        const Quote q = read_quote(item);
        // A stock without a price in this reply keeps its last one.
        if (!q.fresh) { log_w("[%s] missing last/change_pct", q.symbol.c_str()); continue; }
        store.setQuote(q);
        gotAny = true;
      } while (body.read() == ',');
    });
  }

  if (gotAny) {
    store.setProblem("");
    store.quotesDone(time(nullptr));
    return true;
  }
  // The time of the last good prices stays: the "stale" warning looks at it.
  if (g_certRejected)                          store.setProblem("cert error");
  else if (lastCode == 401 || lastCode == 403) store.setProblem("token refused");
  else if (lastCode > 0 && lastCode != 200)    store.setProblem(String("HTTP ") + lastCode);
  else if (lastCode < 0)                       store.setProblem("no server");
  else if (g_outOfMemory)                      store.setProblem("low memory");
  else                                         store.setProblem("no data");
  return true;
}

// GET /history/{symbol}?range=<value> -> { points: [{ts, last}, ...], ... }
void fetchHistory(SettingsStore& settings, QuoteStore& store, const HistoryRequest& request) {
  JsonDocument filter;
  filter["session_open"]      = true;   // range=1d only; absent otherwise
  filter["session_close"]     = true;
  filter["window_open"]       = true;   // range=1d + prepost=1 only
  filter["window_close"]      = true;
  filter["prev_close"]        = true;
  filter["points"][0]["last"] = true;
  filter["points"][0]["ts"]   = true;

  String url = String(cfg::API_BASE) + "/history/" + request.symbol + "?range=" + request.range +
               "&limit=" + String(cfg::HISTORY_POINTS);
  // Extended hours for the intraday view: widens the window to 04:00-20:00 ET.
  // Without it the 1D chart shows yesterday until the regular session opens.
  // The server ignores the flag for crypto and for every other range.
  if (request.range == "1d") url += "&prepost=1";

  History h;
  h.symbol = request.symbol;
  h.range  = request.range;
  h.gen    = request.gen;
  api_get(url, settings.apiKey(), [&](Body& body) {
    JsonDocument doc;
    if (!parsed(deserializeJson(doc, body, DeserializationOption::Filter(filter)))) return;

    // More points than fit are thinned out evenly, first and last included, so
    // the chart still covers the whole range.
    const JsonArrayConst points = doc["points"];
    auto good = [](JsonVariantConst p) { return (p["last"] | 0.0f) > 0; };
    size_t total = 0;
    for (JsonVariantConst p : points) total += good(p);
    const size_t kept  = std::min<size_t>(total, cfg::HISTORY_POINTS);
    size_t at = 0;
    for (JsonVariantConst p : points) {
      if (!good(p)) continue;
      const size_t want = kept > 1 ? h.count * (total - 1) / (kept - 1) : 0;
      if (at++ != want || h.count == kept) continue;
      h.closes[h.count] = p["last"];
      h.times[h.count]  = (time_t)(p["ts"] | 0LL);
      ++h.count;
    }
    h.session_open  = (time_t)(doc["session_open"]  | 0LL);
    h.session_close = (time_t)(doc["session_close"] | 0LL);
    h.window_open   = (time_t)(doc["window_open"]   | 0LL);
    h.window_close  = (time_t)(doc["window_close"]  | 0LL);
    h.prev_close    = doc["prev_close"] | NAN;
  });
  log_i("[%s] history %s: %u points", h.symbol.c_str(), h.range.c_str(), h.count);

  if (h.count >= 2) store.setHistory(h);   // one point draws no line
  else              store.failHistory(h.gen);
}

// GET /logo/{symbol} -> 36x36 pixels, see icon_store.h
void fetchNextIcon(SettingsStore& settings, QuoteStore& store) {
  // Each missing icon gets one try per round of prices.
  static uint32_t round = 0;
  static size_t   next  = 0;
  if (round != store.revision()) {
    round = store.revision();
    next  = 0;
  }

  String   symbol;
  uint32_t version = 0;
  store.read([&](const std::vector<Quote>& quotes) {
    while (!version && next < quotes.size()) {
      const Quote& q = quotes[next++];
      if (!q.icon || icon_store::current(q.symbol, q.icon)) continue;
      symbol  = q.symbol;
      version = q.icon;
    }
  });
  if (!version) return;

  const String url = String(cfg::API_BASE) + "/logo/" + symbol + "?size=" + icon_store::SIDE +
                     "&format=rgb565a8&v=" + String(version, HEX);
  api_get(url, settings.apiKey(), [&](Body& body) {
    if (body.left() != icon_store::BYTES) {
      log_w("[icon] %s: %u bytes, expected %u", symbol.c_str(),
            (unsigned)body.left(), (unsigned)icon_store::BYTES);
      return;
    }
    icon_store::Writer icon(symbol, version, settings.symbols());
    uint8_t chunk[256];
    while (const size_t n = body.readBytes(reinterpret_cast<char*>(chunk), sizeof(chunk))) {
      if (!icon.write(chunk, n)) break;
    }
    if (icon.finish()) log_i("[icon] %s stored", symbol.c_str());
  });
}

}  // namespace fetcher
