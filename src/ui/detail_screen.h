#pragma once

#include <Arduino.h>

class QuoteStore;

// The chart of one stock.
namespace detail_screen {

void show(QuoteStore* store, const String& symbol);
void tick();   // every UI poll: takes over a chart that has arrived

}  // namespace detail_screen
