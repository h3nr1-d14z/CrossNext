#pragma once

#include <memory>
#include <string>
#include <vector>

#include "DiscordCore.h"
#include "activities/CatalogActivity.h"

// One Discord channel through the user's relay: read it, write to it.
class DiscordActivity final : public CatalogActivity {
 public:
  static std::unique_ptr<Activity> create(GfxRenderer&, MappedInputManager&);
  DiscordActivity(GfxRenderer& renderer, MappedInputManager& input) : CatalogActivity("Discord", renderer, input) {}
  void onEnter() override;

 private:
  discord::Config config;
  bool configured = false;
  std::vector<discord::Message> messages;
  std::string latest, status;
  std::vector<std::string> labels;
  std::vector<freeink::ui::ListItem> listItems;
  unsigned long nextPoll = 0, lastRead = 0;
  bool readOnce = false;

  int request(const char* method, const std::string& path, const std::string& body, std::string& answer);
  void poll();
  void compose(const std::string& draft = {});
  void show(bool toBottom);

  void startBrowse() override;
  bool handleCustomInput() override;
  bool hasSearch() const override { return false; }
  void performSearch(const std::string&) override {}
  void downloadFinished(bool) override {}
  void wifiSelectionCancelled() override;
  int listCount() const override;
  void activateIndex(int index) override;
  void onBackButton() override;
  void buildScreen(UiScreen& screen) override;
  void drawFooter() override;
};
