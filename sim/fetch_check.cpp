// Lets the firmware download prices, charts and icons from a scripted server
// that sends them whole, in crumbs, cut off, garbled or not at all. Build and run:
//   cmake -S sim -B sim/build -DSIM_HEADLESS=ON && cmake --build sim/build --target fetch_check
//   (cd sim/build && ./fetch_check)
#include <cmath>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "Arduino.h"
#include "HTTPClient.h"
#include "LittleFS.h"
#include "check.h"

#include "../src/config.h"
#include "../src/net/icon_store.h"
#include "../src/net/quote_fetcher.h"
#include "../src/net/quote_store.h"
#include "../src/settings/settings_store.h"

namespace {

using sim_net::Reply;

QuoteStore    g_store;
SettingsStore g_settings;

struct Stock {
  const char* symbol;
  float       last, change;
  const char* icon;
};
const std::vector<Stock> STOCKS = {
    {"AAPL", 272.35f, -0.31f, "633644d2"},
    {"NVDA", 188.61f, 1.02f, "0a1b2c3d"},
    {"BRK.B", 499.5f, 0.12f, "3d73a717"},
    {"DOGE-USD", 0.12345f, 4.5f, "00000001"},
};

// As the server writes it, with fields the board does not use and the closing
// price in after-hours fields.
std::string quote_json(const Stock& s, float times = 1) {
  char text[512];
  std::snprintf(text, sizeof(text),
                R"({"symbol":"%s","name":"A \"quoted\" name, Inc. [x] {y}","last":%.5f,"change_pct":%.2f,)"
                R"("closes":[%.6f,%.6f,%.6f,%.6f,%.6f],"market_state":"POST","pre_market":null,)"
                R"("pre_market_change_pct":null,"post_market":%.5f,"post_market_change_pct":0.25,"logo":"%s"})",
                s.symbol, s.last * times, s.change, s.last * 0.97f, s.last * 0.98f, s.last * 1.01f,
                s.last * 0.99f, s.last * times, s.last * times * 1.0025f, s.icon);
  return text;
}
std::string quotes_json(float times = 1) {
  std::string text = R"({"server_time":1798300000,"quotes":[)";
  for (const Stock& s : STOCKS) text += (text.back() == '[' ? "" : ",") + quote_json(s, times);
  return text + "],\"delayed\":false}\n";
}

// The connection is closed, the watchlist has no prices.
void reset() {
  sim_net::replies.clear();
  sim_net::packet = 1400;
  g_store.setSymbols({});
  g_store.setProblem("");
  fetcher::releaseApiConnection();
  sim_net::connects = 0;
  sim_net::requests.clear();
}

bool fetch(const Reply& reply) {
  sim_net::replies = {reply};
  return fetcher::fetchQuotes(g_settings, g_store);
}

bool close_to(float a, float b) { return std::fabs(a - b) <= 1e-4f * std::fabs(b); }

// How many stocks have the right price; -1 when one has a wrong price.
int right_prices(float times = 1) {
  int n = 0;
  for (const Stock& s : STOCKS) {
    Quote q;
    if (!g_store.quote(s.symbol, q)) return -1;
    if (!q.fresh) continue;
    if (!close_to(q.last, s.last * times) || !close_to(q.changePct, s.change) || q.closeCount != 5 ||
        !close_to(q.closes[2], s.last * 1.01f) || q.icon != std::strtoul(s.icon, nullptr, 16) ||
        q.session != Session::Post || !close_to(q.extPrice, s.last * times * 1.0025f) ||
        q.extChangePct != 0.25f)
      return -1;
    ++n;
  }
  return n;
}

// One connection for everything so far, and the last reply was read to its end.
bool kept_connection() { return sim_net::connects == 1 && sim_net::incoming.empty(); }

void check_quotes() {
  bool ok = true;
  for (size_t packet : {1400, 1, 2, 3, 7, 127, 128, 129, 300}) {
    reset();
    sim_net::packet = packet;
    ok &= fetch({200, quotes_json()}) && right_prices() == 4;
    ok &= fetch({200, quotes_json(1.1f)}) && right_prices(1.1f) == 4 && kept_connection();
    ok &= g_store.problem().isEmpty();
  }
  check("prices arrive whole and in crumbs of any size", ok);
  check("asked for once, all together",
        sim_net::requests.back() == std::string(cfg::API_BASE) + "/stocks?symbols=AAPL,NVDA,BRK.B,DOGE-USD");

  // The connection breaks at any point: what is complete counts, the rest keeps
  // its last price, and the next reply does not start with old bytes.
  const std::string body = quotes_json();
  ok = true;
  int last = 0;
  for (size_t at = 0; at < body.size(); ++at) {
    reset();
    fetch({200, body, -2, at});
    const int n = right_prices();
    ok &= n >= last && n <= 4 && sim_net::incoming.empty();
    ok &= n > 0 ? g_store.problem().isEmpty() : g_store.problem() == "no data";
    last = n;
    ok &= fetch({200, quotes_json(2)}) && right_prices(2) == 4 && sim_net::connects == 2;
  }
  check("a break anywhere never gives a wrong price", ok && last == 4);

  ok = true;
  for (size_t at : {0, 1, 40, 500, 900, (int)body.size() - 1}) {
    reset();
    const uint32_t started = millis();
    fetch({200, body, -2, std::string::npos, at});
    ok &= right_prices() >= 0 && millis() - started < 25000;
    ok &= fetch({200, quotes_json(2)}) && right_prices(2) == 4;
  }
  check("a server that falls silent is given up", ok);

  reset();
  fetch({200, body});
  struct { const char* what; Reply reply; const char* problem; } bad[] = {
      {"refused key", {401, R"({"detail":"Invalid token"})"}, "token refused"},
      {"server error", {502, "<html>Bad gateway</html>"}, "HTTP 502"},
      {"no answer", {HTTPC_ERROR_CONNECTION_REFUSED}, "no server"},
      {"web page", {200, "<html>Log in to the hotel WiFi</html>"}, "no data"},
      {"no stocks", {200, R"({"quotes":[]})"}, "no data"},
      {"empty reply", {200, ""}, "no data"},
      {"no length", {200, body, -1}, "no data"},
      {"no prices", {200, R"({"quotes":[{"symbol":"AAPL","last":null,"change_pct":null,"logo":null}]})"}, "no data"},
      {"other types", {200, R"({"quotes":[{"symbol":7,"last":"x","change_pct":[],"closes":{},"logo":5},4,"a",null,[]]})"}, "no data"},
  };
  for (const auto& b : bad) {
    fetch(b.reply);
    check(std::string(b.what) + ": the reason is shown, the prices stay",
          g_store.problem() == b.problem && right_prices() == 4);
  }
  check("the next good reply clears it", fetch({200, body}) && g_store.problem().isEmpty());

  // Cloudflare drops idle connections; the board notices on the next request.
  sim_net::connects = 0;
  sim_net::replies = {{HTTPC_ERROR_CONNECTION_LOST}, {200, quotes_json(3)}};
  fetcher::fetchQuotes(g_settings, g_store);
  check("a connection that went stale is opened again", right_prices(3) == 4 && sim_net::connects == 1);

  reset();
  sim_net::tlsError = -0x2700;
  fetch({HTTPC_ERROR_CONNECTION_REFUSED});
  const bool certificate = g_store.problem() == "cert error" && fetcher::sawHttpResponseThisCycle();
  check("a wrong certificate: every trusted root is tried, then the reason shown",
        certificate && sim_net::requests.size() > 1);
  WiFi.dns = false;
  fetch({HTTPC_ERROR_CONNECTION_REFUSED});
  check("no name lookup: no server, not the certificate",
        g_store.problem() == "no server" && !fetcher::sawHttpResponseThisCycle());
  WiFi.dns = true;
  sim_net::tlsError = 0;

  // Anything may arrive. Nothing to compare: the sanitizers watch.
  std::mt19937 random(7);
  for (int round = 0; round < 20000; ++round) {
    std::string text = body;
    for (int n = 1 + random() % 6; n--;) {
      const size_t at = random() % text.size();
      switch (random() % 4) {
        case 0:  text[at] = (char)random(); break;
        case 1:  text.erase(at, random() % 40); break;
        case 2:  text.insert(at, 1 + random() % 5, "[]{},:\"0-"[random() % 9]); break;
        default: text.insert(at, text.substr(random() % text.size(), random() % 60));
      }
    }
    fetch({200, text, random() % 8 ? -2 : (long)(random() % 3000)});
  }
  reset();
  check("20000 garbled replies do no harm", fetch({200, body}) && right_prices() == 4);
}

// ---- Charts ----------------------------------------------------------------

std::string history_json(int points, const char* extra = "") {
  std::string text = std::string("{\"symbol\":\"AAPL\",") + extra + "\"points\":[";
  for (int i = 0; i < points; ++i) {
    char point[96];
    std::snprintf(point, sizeof(point), R"(%s{"ts":%d,"last":%.2f,"volume":123})", i ? "," : "",
                  1798300000 + i * 600, 100 + i * 0.5f);
    text += point;
  }
  return text + "]}";
}

QuoteStore::Fetch chart(const char* range, const Reply& reply, History& out) {
  const uint32_t gen = g_store.requestHistory("AAPL", range);
  HistoryRequest request;
  if (!g_store.takePendingHistory(request)) return QuoteStore::Fetch::Waiting;
  sim_net::replies = {reply};
  fetcher::fetchHistory(g_settings, g_store, request);
  return g_store.history(gen, out);
}

void check_history() {
  using Fetch = QuoteStore::Fetch;
  reset();
  History h;
  const char* times = R"("session_open":1798300600,"session_close":1798320000,"window_open":1798290000,)"
                      R"("window_close":1798330000,"prev_close":99.5,)";
  bool ok = chart("1d", {200, history_json(60, times)}, h) == Fetch::Ready && h.count == 60 &&
            h.closes[59] == 129.5f && h.times[59] == 1798300000 + 59 * 600 && h.prev_close == 99.5f &&
            h.session_open == 1798300600 && h.window_close == 1798330000;
  check("a day's chart with its hours", ok);
  check("asked for with the hours around the session",
        sim_net::requests.back() == std::string(cfg::API_BASE) + "/history/AAPL?range=1d&limit=60&prepost=1");

  ok = chart("1y", {200, history_json(2)}, h) == Fetch::Ready && h.count == 2 && h.session_open == 0 &&
       std::isnan(h.prev_close);
  check("two points are a chart, without hours", ok);
  check("only the day has them", sim_net::requests.back().find("prepost") == std::string::npos);
  ok = true;
  for (int points : {61, 100, 119, 120, 121, 500}) {
    ok &= chart("max", {200, history_json(points)}, h) == Fetch::Ready && h.count == 60 &&
          h.closes[0] == 100 && h.closes[59] == 100 + (points - 1) * 0.5f;
    for (int i = 1; i < 60; ++i) ok &= h.times[i] > h.times[i - 1];
  }
  check("too many points: thinned out, first and last stay", ok);
  ok = chart("1w", {200, R"({"points":[{"ts":1,"last":5},{"ts":2,"last":null},{"ts":3,"last":0},)"
                         R"({"ts":4,"last":-1},{"ts":5,"last":6},7,null]})"}, h) == Fetch::Ready &&
       h.count == 2 && h.times[1] == 5;
  check("points without a price are left out", ok);

  ok = true;
  for (const Reply& r : {Reply{200, history_json(1)}, Reply{200, "{}"}, Reply{200, "oops"}, Reply{404, "{}"},
                         Reply{-1}, Reply{200, history_json(60), -1}})
    ok &= chart("1mo", r, h) == Fetch::Failed;
  const std::string body = history_json(60, times);
  for (size_t at = 0; at + 1 < body.size(); at += 7) ok &= chart("1d", {200, body, -2, at}, h) == Fetch::Failed;
  check("anything less is a failure, not half a chart", ok);
  check("and the next one works", chart("1d", {200, body}, h) == Fetch::Ready && h.count == 60);

  const uint32_t first = g_store.requestHistory("AAPL", "1d");
  HistoryRequest late;
  g_store.takePendingHistory(late);
  g_store.requestHistory("AAPL", "1y");
  sim_net::replies = {{200, body}};
  fetcher::fetchHistory(g_settings, g_store, late);
  check("an answer that comes too late is dropped", g_store.history(first, h) != Fetch::Ready);
}

// ---- Icons -----------------------------------------------------------------

std::string icon(char seed) {
  std::string pixels(icon_store::BYTES, 0);
  for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = (char)(seed * 31 + i * 7 + (i >> 8));
  return pixels;
}
bool stored(const char* symbol, char seed) {
  const lv_image_dsc_t* d = icon_store::find(symbol);
  return d && d->data_size == icon_store::BYTES && !std::memcmp(d->data, icon(seed).data(), icon_store::BYTES);
}
// Asks for icons until the firmware has no more to ask for.
int fetch_icons(const std::vector<Reply>& replies) {
  sim_net::replies.assign(replies.begin(), replies.end());
  const size_t before = sim_net::requests.size();
  for (int i = 0; i < 20; ++i) fetcher::fetchNextIcon(g_settings, g_store);
  return sim_net::requests.size() - before;
}

void check_icons() {
  reset();
  fetch({200, quotes_json()});
  sim_net::packet = 333;
  const int asked = fetch_icons({{200, icon(1)}, {200, icon(2)}, {200, icon(3)}, {200, icon(4)}});
  check("one request per missing icon", asked == 4 && kept_connection());
  check("asked for in the size of the screen",
        sim_net::requests[1] == std::string(cfg::API_BASE) + "/logo/AAPL?size=36&format=rgb565a8&v=633644d2");
  check("stored bit by bit as sent",
        stored("AAPL", 1) && stored("NVDA", 2) && stored("BRK.B", 3) && stored("DOGE-USD", 4));
  fetch({200, quotes_json()});
  check("not asked for again", fetch_icons({}) == 0);
  icon_store::begin(nullptr);
  check("still there after a restart", stored("AAPL", 1) && stored("DOGE-USD", 4) && fetch_icons({}) == 0);

  // A new version of one icon.
  std::string body = quotes_json();
  body.replace(body.find("0a1b2c3d"), 8, "0a1b2c3e");
  fetch({200, body});
  bool ok = fetch_icons({{200, icon(9).substr(1)}}) == 1 && !stored("NVDA", 9);
  check("a reply of the wrong size is not stored, and tried once per round", ok);
  for (size_t at : {0, 1, 255, 256, 257, 2592, (int)icon_store::BYTES - 1}) {
    fetch({200, body});
    ok &= fetch_icons({{200, icon(9), -2, at}}) == 1 && !icon_store::find("NVDA");
  }
  check("neither is half an icon", ok);
  fetch({200, body});
  ok = fetch_icons({{404, "{}"}}) == 1;
  fetch({200, body});
  ok &= fetch_icons({{200, icon(9)}}) == 1 && stored("NVDA", 9) && stored("AAPL", 1) && stored("BRK.B", 3);
  check("the new one replaces the old one, the others stay", ok);
}

}  // namespace

int main() {
  std::filesystem::remove_all("fetch_check_data");
  std::filesystem::create_directories("fetch_check_data");
  std::filesystem::current_path("fetch_check_data");
  LittleFS.begin();
  g_store.begin();
  g_settings.begin("");
  icon_store::begin(nullptr);

  g_settings.update("", 60, "AAPL,NVDA,BRK.B,DOGE-USD");
  check("without a key nothing is asked",
        !fetcher::fetchQuotes(g_settings, g_store) && g_store.problem() == "no API token" && sim_net::requests.empty());
  g_settings.update("key", 60, "AAPL,NVDA,BRK.B,DOGE-USD");

  check_quotes();
  check_history();
  check_icons();
  return checked();
}
