#include "quote_store.h"

void QuoteStore::begin() {
  _mu = xSemaphoreCreateMutex();
}

void QuoteStore::setSymbols(const std::vector<String>& symbols) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  bool same = symbols.size() == _quotes.size();
  for (size_t i = 0; same && i < symbols.size(); ++i) same = _quotes[i].symbol == symbols[i];
  if (!same) {
    std::vector<Quote> next(symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i) {
      next[i].symbol = symbols[i];
      for (const Quote& q : _quotes) {
        if (q.symbol == symbols[i]) next[i] = q;
      }
    }
    _quotes = std::move(next);
    _revision = _revision + 1;
  }
  xSemaphoreGive(_mu);
}

void QuoteStore::setQuote(const Quote& q) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  for (Quote& old : _quotes) {
    if (old.symbol == q.symbol) old = q;
  }
  xSemaphoreGive(_mu);
}

void QuoteStore::quotesDone(time_t epoch) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  _lastUpdate = epoch;
  _revision = _revision + 1;
  xSemaphoreGive(_mu);
}

bool QuoteStore::quote(const String& symbol, Quote& out) const {
  bool found = false;
  read([&](const std::vector<Quote>& quotes) {
    for (const Quote& q : quotes) {
      if (q.symbol != symbol) continue;
      out = q;
      found = true;
      return;
    }
  });
  return found;
}

time_t QuoteStore::lastUpdate() const {
  xSemaphoreTake(_mu, portMAX_DELAY);
  time_t v = _lastUpdate;
  xSemaphoreGive(_mu);
  return v;
}

void QuoteStore::setProblem(const String& text) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  _problem = text;
  xSemaphoreGive(_mu);
}

String QuoteStore::problem() const {
  xSemaphoreTake(_mu, portMAX_DELAY);
  String copy = _problem;
  xSemaphoreGive(_mu);
  return copy;
}

uint32_t QuoteStore::requestHistory(const String& symbol, const String& range) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  _pendingHistory.symbol = symbol;
  _pendingHistory.range  = range;
  const uint32_t gen     = ++_pendingHistory.gen;
  _historyPending        = true;
  _historyState          = Fetch::Waiting;
  xSemaphoreGive(_mu);
  return gen;
}

bool QuoteStore::takePendingHistory(HistoryRequest& out) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  const bool had = _historyPending;
  if (had) out = _pendingHistory;
  _historyPending = false;
  xSemaphoreGive(_mu);
  return had;
}

void QuoteStore::setHistory(const History& h) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  if (h.gen == _pendingHistory.gen) {
    _history      = h;
    _historyState = Fetch::Ready;
  }
  xSemaphoreGive(_mu);
}

void QuoteStore::failHistory(uint32_t gen) {
  xSemaphoreTake(_mu, portMAX_DELAY);
  if (gen == _pendingHistory.gen) _historyState = Fetch::Failed;
  xSemaphoreGive(_mu);
}

QuoteStore::Fetch QuoteStore::history(uint32_t gen, History& out) const {
  xSemaphoreTake(_mu, portMAX_DELAY);
  const Fetch state = gen == _pendingHistory.gen ? _historyState : Fetch::Waiting;
  if (state == Fetch::Ready) out = _history;
  xSemaphoreGive(_mu);
  return state;
}
