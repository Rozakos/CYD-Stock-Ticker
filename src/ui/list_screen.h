#pragma once

class QuoteStore;
class SettingsStore;

// The watchlist, the screen the ticker normally shows.
namespace list_screen {

// Both are borrowed for as long as the program runs.
void init(QuoteStore* store, SettingsStore* settings);
void show();
void tick();   // every UI poll: takes over new prices and the time

}  // namespace list_screen
