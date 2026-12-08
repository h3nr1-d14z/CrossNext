#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Prices.h"
#include "activities/CatalogActivity.h"

// Picks what the Today sleep screen follows, and shows the prices.
class PricesActivity final : public CatalogActivity {
 public:
  static std::unique_ptr<Activity> create(GfxRenderer&, MappedInputManager&);
  PricesActivity(GfxRenderer& renderer, MappedInputManager& input) : CatalogActivity("Prices", renderer, input) {}
  void onEnter() override;

 private:
  enum class Act : uint8_t { Update, Remove, Add, Type };
  struct Row {
    Act act;
    std::string label, subtitle, value;
    std::string target;  // id, or for Type the source letter
  };
  std::vector<Row> rows;
  std::vector<freeink::ui::ListItem> listItems;

  void show(const char* message = nullptr);
  void add(const std::string& id);
  void type(char source);

  void startBrowse() override;
  bool hasSearch() const override { return false; }
  void performSearch(const std::string&) override {}
  void downloadFinished(bool) override {}
  void wifiSelectionCancelled() override { show(); }
  int listCount() const override { return state == State::BROWSING ? static_cast<int>(rows.size()) : 0; }
  void activateIndex(int index) override;
  void onBackButton() override;
  void buildScreen(UiScreen& screen) override;
  void drawFooter() override;
};
