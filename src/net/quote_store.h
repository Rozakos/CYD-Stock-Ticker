#pragma once

#include <Arduino.h>
#include <math.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <vector>

#include "../config.h"

// The API's market_state field; Unknown when an older API omits it (the
// parser then falls back to inferring Pre/Post from the price fields).
enum class Session : uint8_t {
  Unknown = 0,
  Pre,
  Regular,
  Post,
  Closed,
};

// Nothing in here owns a heap block (a String keeps up to 14 characters inline,
// symbols have at most 12), so a watchlist is one block however long it is.
struct Quote {
  String   symbol;
  float    last         = NAN;
  float    changePct    = NAN;
  // Latest price outside regular hours and its change versus the regular close.
  // NAN during the regular session, or when the API has none.
  float    extPrice     = NAN;
  float    extChangePct = NAN;
  bool     fresh        = false;
  // Version of the company icon on the server, 0 while it has none.
  uint32_t icon         = 0;
  // One symbol speaks for the whole (US-equity) watchlist: it drives the
  // status-bar title and the night palette.
  Session  session      = Session::Unknown;
  uint8_t  closeCount   = 0;
  float    closes[cfg::SPARKLINE_POINTS] = {};   // oldest first

  bool  extended() const { return !isnan(extPrice); }
  // What the screens show: the extended-hours print when there is one.
  float shownPrice() const { return extended() ? extPrice : last; }
  float shownChange() const { return extended() ? extChangePct : changePct; }
};

// One chart, oldest point first.
struct History {
  String   symbol;
  String   range;       // API range token: "1d", "1w", "1mo", "6mo", "1y", ...
  uint32_t gen   = 0;   // the requestHistory() call this answers
  uint8_t  count = 0;
  float    closes[cfg::HISTORY_POINTS] = {};
  time_t   times[cfg::HISTORY_POINTS]  = {};
  // range "1d" only, epoch seconds, 0 = unknown. The axis spans the window
  // (04:00-20:00 New York); the regular session is marked inside it.
  time_t   session_open  = 0;
  time_t   session_close = 0;
  time_t   window_open   = 0;
  time_t   window_close  = 0;
  // Previous regular close, the baseline of the day change. NAN when unknown.
  float    prev_close    = NAN;
};

struct HistoryRequest {
  String   symbol;
  String   range;
  uint32_t gen = 0;
};

class QuoteStore {
 public:
  void begin();

  // The watchlist. A stock that stays keeps its last price.
  void setSymbols(const std::vector<String>& symbols);
  // A new price for a stock of the list. Prices are replaced in place, so a
  // refresh allocates nothing; call quotesDone() after the last one.
  void setQuote(const Quote& q);
  void quotesDone(time_t epoch);

  // Looks at the quotes in place. The store is locked meanwhile: be quick, and
  // call nothing of the store from inside.
  template <typename F>
  void read(F look) const {
    xSemaphoreTake(_mu, portMAX_DELAY);
    look(_quotes);
    xSemaphoreGive(_mu);
  }
  // Copies one quote. False when the symbol is not in the list.
  bool quote(const String& symbol, Quote& out) const;

  time_t   lastUpdate() const;
  // Changes with every new watchlist and every round of prices.
  uint32_t revision() const { return _revision; }

  // Why quotes are not arriving, in a few words for the status bar
  // ("cert error", "token refused", ...). Empty while they are.
  void   setProblem(const String& text);
  String problem() const;

  // A chart, from the UI's request to the net task's answer. A new request
  // cancels the one before it: an answer that comes too late is dropped.
  enum class Fetch : uint8_t { Waiting, Ready, Failed };

  uint32_t requestHistory(const String& symbol, const String& range);
  bool     takePendingHistory(HistoryRequest& out);
  bool     historyPending() const { return _historyPending; }
  void     setHistory(const History& h);
  void     failHistory(uint32_t gen);
  // The state of request `gen`; copies the chart when it is ready.
  Fetch    history(uint32_t gen, History& out) const;

 private:
  mutable SemaphoreHandle_t _mu = nullptr;
  std::vector<Quote> _quotes;
  time_t             _lastUpdate = 0;
  String             _problem;
  volatile uint32_t  _revision   = 0;
  History            _history;
  Fetch              _historyState   = Fetch::Waiting;
  HistoryRequest     _pendingHistory;              // its gen is the latest one
  volatile bool      _historyPending = false;
};
