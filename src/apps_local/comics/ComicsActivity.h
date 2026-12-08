#pragma once

#include <memory>
#include <string>
#include <vector>

#include "activities/CatalogActivity.h"

// Comics kept as numbered .xtch volumes in /Comics: continue a series, fetch the
// volumes that come next from the home comic server, clear out the finished ones.
// The server's address is the one in the "truyen" plugin's config.json.
class ComicsActivity final : public CatalogActivity {
 public:
  static std::unique_ptr<Activity> create(GfxRenderer&, MappedInputManager&);
  ComicsActivity(GfxRenderer& renderer, MappedInputManager& input) : CatalogActivity("Comics", renderer, input) {}
  void onEnter() override;

 private:
  enum class View : uint8_t { Series, Volumes, Server };
  enum class Act : uint8_t { OpenSeries, OpenServer, Read, Next, Clean, Folder, Fetch };
  struct Row {
    Act act;
    std::string label, subtitle, value;
    std::string target;  // series, card path or server path
  };

  View view = View::Series;
  std::string series;              // open series
  std::vector<std::string> paths;  // its volumes on the card, in order
  std::vector<std::string> finished;
  std::vector<Row> rows;
  std::vector<freeink::ui::ListItem> listItems;
  std::string server;               // "http://host:port/secret"
  std::vector<std::string> trail;   // server folders above the open one
  std::string folder;               // server path being shown, "" for its root
  bool fetchNext = false;           // what to do once Wi-Fi is up

  void show(View next, std::vector<Row> content);
  void showSeries();
  void showVolumes(const std::string& name);
  void browse(const std::string& path);
  bool list(const std::string& url, std::vector<Row>& out);
  void download(std::vector<Row> volumes);
  bool loadServer();

  void startBrowse() override;
  bool hasSearch() const override { return false; }
  void performSearch(const std::string&) override {}
  void downloadFinished(bool cancelled) override;
  void wifiSelectionCancelled() override { onBackButton(); }
  int listCount() const override { return state == State::BROWSING ? static_cast<int>(rows.size()) : 0; }
  void activateIndex(int index) override;
  void onBackButton() override;
  void buildScreen(UiScreen& screen) override;
  void drawFooter() override;
};
