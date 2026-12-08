#pragma once
// Prices for the Today sleep screen and the Prices app, kept on the card.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "PriceCore.h"

namespace prices {
struct Item {
  std::string id;
  int64_t at = 0;            // when the price was fetched, 0 for never
  std::vector<double> days;  // see parse()
};

// What is followed, in order. Bitcoin and SJC gold until something is picked.
std::vector<Item> load();
// Saves the choice; what is new is fetched at the next chance.
bool pick(const std::vector<Item>& items);
bool due(int64_t now);
// Needs a connection. True when a price came in.
bool run(int64_t now, const std::function<bool()>& shouldAbort);
}  // namespace prices
