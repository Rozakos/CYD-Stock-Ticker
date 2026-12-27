#include "fake_data.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "../src/net/icon_store.h"
#include "../src/net/quote_store.h"

namespace fake_data {

namespace {

Quote make(const char* sym, float last, float pct,
           std::initializer_list<float> spark) {
  Quote q;
  q.symbol    = sym;
  q.last      = last;
  q.changePct = pct;
  q.fresh     = true;
  std::copy(spark.begin(), spark.end(), q.closes);
  q.closeCount = (uint8_t)spark.size();
  return q;
}

void set_history(QuoteStore& store, const char* symbol, const char* range,
                 const std::vector<float>& closes, time_t step_s, unsigned gen) {
  History h;
  h.symbol = symbol;
  h.range  = range;
  h.gen    = gen;
  h.count  = (uint8_t)std::min<size_t>(closes.size(), cfg::HISTORY_POINTS);
  std::copy_n(closes.begin(), h.count, h.closes);
  const time_t now  = std::time(nullptr);
  const int    last = h.count - 1;
  if (std::strcmp(range, "1d") == 0) {
    // What the API returns for range=1d&prepost=1, in Greek time: a window from
    // 11:00 to 03:00 with the regular session from 16:30 to 23:00 inside it,
    // and points until 21:40. Yesterday, so that it does not depend on the hour.
    std::tm lt = *std::localtime(&now);
    lt.tm_hour = lt.tm_min = lt.tm_sec = 0;
    const time_t midnight = std::mktime(&lt) - 86400;
    h.window_open   = midnight + 11 * 3600;
    h.window_close  = midnight + 27 * 3600;
    h.session_open  = midnight + 16 * 3600 + 1800;
    h.session_close = midnight + 23 * 3600;
    h.prev_close    = h.closes[0] - 1.5f;
    const time_t end = midnight + 21 * 3600 + 2400;
    for (int i = 0; i <= last; ++i) {
      h.times[i] = h.window_open + (time_t)((long long)(end - h.window_open) * i / last);
    }
  } else {
    for (int i = 0; i <= last; ++i) h.times[i] = now - (time_t)(last - i) * step_s;
  }
  store.setHistory(h);
}

}  // namespace

void seed(QuoteStore& store) {
  Quote qs[] = {
    make("AAPL", 192.13f, +1.42f,
         {188.0f, 189.2f, 190.1f, 188.7f, 189.9f, 190.4f, 191.2f, 191.5f, 190.9f, 192.13f}),
    make("MSFT", 415.87f, +0.32f,
         {410.0f, 411.5f, 412.8f, 413.1f, 414.0f, 414.6f, 415.0f, 415.2f, 414.9f, 415.87f}),
    make("NVDA", 871.55f, -2.18f,
         {900.0f, 895.0f, 892.4f, 888.1f, 885.2f, 883.0f, 879.5f, 876.0f, 874.0f, 871.55f}),
    make("TSLA", 174.20f, +3.85f,
         {165.0f, 166.2f, 167.8f, 169.0f, 170.5f, 171.4f, 172.1f, 173.0f, 173.6f, 174.20f}),
    make("GOOG", 178.65f, -0.74f,
         {180.0f, 180.2f, 179.6f, 179.8f, 179.2f, 178.9f, 179.0f, 178.5f, 178.8f, 178.65f}),
  };
  // Extended-hours samples so the after-market moon + readout can be previewed:
  // NVDA in post-market (down), TSLA in pre-market (up). The session fields
  // drive the status bar (AFTER HOURS title + crescent) and the night
  // palette — the first fresh symbol reporting one speaks for the list.
  qs[2].extPrice = 869.00f; qs[2].extChangePct = -0.29f;
  qs[2].session = Session::Post;
  qs[3].extPrice = 176.50f; qs[3].extChangePct = +1.32f;
  qs[3].session = Session::Pre;
  std::vector<String> symbols;
  for (const Quote& q : qs) symbols.push_back(q.symbol);
  store.setSymbols(symbols);
  for (const Quote& q : qs) store.setQuote(q);
  store.quotesDone(std::time(nullptr));
}

void seed_range_history(QuoteStore& store, const char* symbol, const char* range,
                        unsigned gen) {
  String r(range ? range : "");
  if (r == "1d") {
    set_history(store, symbol, "1d", {
      875.0f, 875.4f, 875.1f, 876.0f, 876.5f, 876.1f, 877.0f, 877.4f,
      878.0f, 878.3f, 878.9f, 879.5f
    }, 60, gen);
  } else if (r == "5d") {
    // Real backend returns intraday-resolution data for 5d (handful of
    // candles per day): 6-hour spacing across 5 calendar days. The labels
    // must still be dates here, not times of day.
    set_history(store, symbol, "5d", {
      900.0f, 901.2f, 898.5f, 897.0f,
      895.0f, 896.5f, 894.0f, 892.5f,
      890.0f, 888.5f, 887.0f, 885.5f,
      884.0f, 883.5f, 881.5f, 880.0f,
      879.5f, 881.0f, 879.5f, 879.5f
    }, 21600, gen);
  } else if (r == "1w") {
    set_history(store, symbol, "1w", {
      860.0f, 864.0f, 868.0f, 872.0f, 875.5f, 879.5f
    }, 86400, gen);
  } else if (r == "1mo") {
    set_history(store, symbol, "1mo", {
      840, 845, 850, 848, 855, 860, 866, 870, 875, 879.5f
    }, 86400, gen);
  } else if (r == "6mo") {
    // ~6 months of daily-ish data — 30 points at one-week spacing covers
    // roughly Nov..May. Demonstrates the fetcher's downsampling result
    // shape: a 6-month chart whose first tick is genuinely months earlier
    // than the last (the previous bug rendered 6M with only ~30 days
    // spanned because the fetcher kept the tail and dropped the head).
    set_history(store, symbol, "6mo", {
      980, 972, 965, 955, 948, 942, 935, 930, 924, 918,
      915, 910, 905, 902, 898, 894, 890, 886, 884, 880,
      878, 875, 872, 870, 869, 873, 876, 878, 880, 879.5f
    }, 86400 * 6, gen);
  }
}

void seed_icons(const char* folder, const std::vector<String>& symbols) {
  static uint8_t pixels[icon_store::BYTES + 1];
  for (const String& symbol : symbols) {
    const std::string path = std::string(folder) + "/" + symbol.c_str() + ".bin";
    std::FILE* f = std::fopen(path.c_str(), "rb");
    const size_t n = f ? std::fread(pixels, 1, sizeof(pixels), f) : 0;
    if (f) std::fclose(f);
    if (n != icon_store::BYTES) continue;
    icon_store::Writer icon(symbol, 1, symbols);
    icon.write(pixels, n);
    icon.finish();
  }
}

}  // namespace fake_data
