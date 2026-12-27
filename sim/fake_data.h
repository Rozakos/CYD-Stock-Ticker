#pragma once

#include <Arduino.h>

#include <vector>

class QuoteStore;

namespace fake_data {

void seed(QuoteStore& store);
// Answers a HistoryRequest with made-up prices.
void seed_range_history(QuoteStore& store, const char* symbol, const char* range,
                        unsigned gen);
// Stores <SYMBOL>.bin of a folder as the icons of these stocks. Get one with
//   curl -H "Authorization: Bearer $KEY" "$API/logo/AAPL?size=36&format=rgb565a8" -o AAPL.bin
void seed_icons(const char* folder, const std::vector<String>& symbols);

}  // namespace fake_data
