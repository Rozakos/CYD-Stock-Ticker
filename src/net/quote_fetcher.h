#pragma once

class SettingsStore;
class QuoteStore;
struct HistoryRequest;

// All requests to the price server. Net task only: it owns the connection,
// which stays open between them.
namespace fetcher {

// Fetches the prices of the whole watchlist. False when there is nothing to ask
// for yet (no stocks or no API token).
bool fetchQuotes(SettingsStore& settings, QuoteStore& store);

// Answers a QuoteStore::requestHistory() call.
void fetchHistory(SettingsStore& settings, QuoteStore& store, const HistoryRequest& request);

// Downloads at most one missing or outdated company icon.
void fetchNextIcon(SettingsStore& settings, QuoteStore& store);

// True when at least one HTTP request during the most recent fetchQuotes
// cycle got a real server response (any status > 0, including 401/5xx).
// False means every attempt died at the transport layer, the signal the
// net task's watchdog uses to tell a wedged TCP stack (reboot-worthy) from
// a server-side problem like a bad token (never reboot-worthy).
bool sawHttpResponseThisCycle();

// Drops the persistent API connection; the next request opens a new one. That
// needs ~35 KB of heap in one piece, so only do it when the connection is broken.
void releaseApiConnection();

}  // namespace fetcher
