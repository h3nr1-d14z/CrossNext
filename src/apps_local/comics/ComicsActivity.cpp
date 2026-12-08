#include "ComicsActivity.h"

#include <ArduinoJson.h>
#include <FsHelpers.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>

#include "ComicNames.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "activities/ActivityManager.h"
#include "activities/util/ConfirmationActivity.h"
#include "apps_local/Shelf.h"
#include "apps_local/plugins/PluginCatalogScreen.h"
#include "apps_local/ui/PixelMenuTheme.h"
#include "components/CatalogScreens.h"
#include "components/UITheme.h"
#include "util/BookCacheUtils.h"
#include "util/BookProgress.h"
#include "util/PluginHttp.h"
#include "util/PluginLocations.h"

namespace fui = freeink::ui;

namespace {
constexpr char DIR[] = "/Comics";
constexpr size_t BATCH = 5;

std::string cardPath(const std::string& title) { return std::string(DIR) + "/" + title + ".xtch"; }

std::vector<std::string> comicsOnCard() {
  std::vector<std::string> found;
  auto dir = Storage.open(DIR);
  if (!dir || !dir.isDirectory()) return found;
  char name[256];
  for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
    if (file.isDirectory()) continue;
    file.getName(name, sizeof(name));
    if (name[0] != '.' && FsHelpers::hasXtcExtension(name)) found.emplace_back(name);
  }
  std::sort(found.begin(), found.end(), FsHelpers::naturalLess);
  return found;
}

std::string count(const size_t n, const StrId one, const StrId many) {
  char text[64];
  std::snprintf(text, sizeof(text), I18N.get(n == 1 ? one : many), static_cast<unsigned>(n));
  return text;
}
}  // namespace

std::unique_ptr<Activity> ComicsActivity::create(GfxRenderer& renderer, MappedInputManager& input) {
  return makeUniqueNoThrow<ComicsActivity>(renderer, input);
}

void ComicsActivity::onEnter() {
  CatalogActivity::onEnter();
  showSeries();
}

void ComicsActivity::show(const View next, std::vector<Row> content) {
  {
    RenderLock lock(*this);
    closeRouting();  // taps must not land on the rows being replaced
    view = next;
    listItems.clear();
    rows = std::move(content);
    nav.reset();
    state = State::BROWSING;
  }
  requestUpdate();
}

void ComicsActivity::showSeries() {
  std::vector<Row> content;
  size_t volumes = 0;
  const auto close = [&] {
    if (volumes) content.back().subtitle = count(volumes, StrId::STR_COMICS_VOLUME_ONE, StrId::STR_COMICS_VOLUMES);
    volumes = 0;
  };
  for (const auto& name : comicsOnCard()) {
    const std::string owner{comics::seriesOf(comics::stemOf(name))};
    if (content.empty() || content.back().target != owner) {
      close();
      content.push_back({Act::OpenSeries, owner, "", ">", owner});
    }
    ++volumes;
  }
  close();
  content.push_back({Act::OpenServer, tr(STR_COMICS_GET), tr(STR_COMICS_GET_HINT), ">", ""});
  series.clear();
  show(View::Series, std::move(content));
}

void ComicsActivity::showVolumes(const std::string& name) {
  series = name;
  paths.clear();
  finished.clear();
  for (const auto& file : comicsOnCard())
    if (comics::seriesOf(comics::stemOf(file)) == name) paths.push_back(std::string(DIR) + "/" + file);
  if (paths.empty()) {
    showSeries();
    return;
  }

  std::vector<int> percent;
  percent.reserve(paths.size());
  for (const auto& path : paths) percent.push_back(loadBookProgress(path));

  // Where to go on: the volume read last, else the furthest one opened. A
  // finished one hands over to the next.
  size_t current = 0;
  bool opened = false;
  for (const auto& book : RECENT_BOOKS.getBooks()) {
    const auto at = std::find(paths.begin(), paths.end(), book.path);
    if (at == paths.end()) continue;
    current = at - paths.begin();
    opened = true;
    break;
  }
  for (size_t n = paths.size(); !opened && n-- > 0;)
    if (percent[n] >= 0) {
      current = n;
      opened = true;
    }
  while (current + 1 < paths.size() && percent[current] >= 100) ++current;
  const bool allRead = percent[current] >= 100;

  const auto progress = [](const int value) {
    return value < 0 ? std::string{} : value >= 100 ? std::string{tr(STR_COMICS_READ)} : std::to_string(value) + "%";
  };
  const auto volume = [](const std::string& path) { return std::string{comics::volumeOf(comics::stemOf(path))}; };
  std::vector<Row> content;
  content.reserve(paths.size() + 3);
  if (!allRead)
    content.push_back({Act::Read, opened ? tr(STR_COMICS_CONTINUE) : tr(STR_COMICS_START), volume(paths[current]),
                       progress(percent[current]), paths[current]});
  content.push_back({Act::Next, tr(STR_COMICS_NEXT), std::string{tr(STR_COMICS_AFTER)} + volume(paths.back()), "", ""});
  for (size_t n = 0; n < paths.size(); ++n)
    // The last volume stays: it is what "next" counts from.
    if (percent[n] >= 100 && n + 1 < paths.size()) finished.push_back(paths[n]);
  if (!finished.empty())
    content.push_back({Act::Clean, tr(STR_COMICS_CLEAN),
                       count(finished.size(), StrId::STR_COMICS_VOLUME_ONE, StrId::STR_COMICS_VOLUMES), "", ""});
  for (size_t n = 0; n < paths.size(); ++n)
    content.push_back({Act::Read, volume(paths[n]), "", progress(percent[n]), paths[n]});
  show(View::Volumes, std::move(content));
}

bool ComicsActivity::loadServer() {
  if (!server.empty()) return true;
  const std::string dir = PluginLocations::findPluginDirOnDisk("truyen");
  std::string text;
  JsonDocument doc;
  if (!dir.empty() && Storage.readFileToString("COMIC", dir + "/config.json", 1024, text) &&
      deserializeJson(doc, text) == DeserializationError::Ok)
    server = doc["server"] | "";
  while (!server.empty() && server.back() == '/') server.pop_back();
  if (!server.empty()) return true;
  fail(StrId::STR_COMICS_NO_SERVER);
  return false;
}

bool ComicsActivity::list(const std::string& url, std::vector<Row>& out) {
  std::string body;
  std::vector<comics::Entry> entries;
  if (!HttpDownloader::fetchUrl(url, body) || !comics::parse(body, entries)) {
    fail(StrId::STR_COMICS_UNREACHABLE);
    return false;
  }
  for (auto& entry : entries)
    out.push_back({entry.folder ? Act::Folder : Act::Fetch, entry.title, entry.note,
                   entry.folder                                        ? ">"
                   : Storage.exists(cardPath(entry.title).c_str()) ? tr(STR_COMICS_ON_CARD)
                                                                       : "",
                   entry.url});
  return true;
}

// Runs once Wi-Fi is up, and again on Retry.
void ComicsActivity::startBrowse() {
  if (!loadServer()) return;
  if (!fetchNext) {
    browse(folder);
    return;
  }
  beginLoading();
  std::vector<Row> volumes;
  if (!list(server + "/?after=" + pluginhttp::urlEncodeQuery(std::string{comics::stemOf(paths.back())}), volumes))
    return;
  if (volumes.empty()) {
    fail(StrId::STR_COMICS_NO_MORE);
    return;
  }
  download(std::move(volumes));
}

void ComicsActivity::browse(const std::string& path) {
  beginLoading();
  std::vector<Row> content;
  const size_t root = server.find('/', server.find("//") + 2);
  if (!list(path.empty() ? server + "/" : server.substr(0, root) + path, content)) return;
  show(View::Server, std::move(content));
}

void ComicsActivity::download(std::vector<Row> volumes) {
  const size_t root = server.find('/', server.find("//") + 2);
  volumes.erase(std::remove_if(volumes.begin(), volumes.end(),
                               [](const Row& row) { return Storage.exists(cardPath(row.label).c_str()); }),
                volumes.end());
  if (!Storage.ensureDirectoryExists(DIR)) {
    fail(StrId::STR_DOWNLOAD_FAILED);
    return;
  }
  auto result = HttpDownloader::OK;
  for (size_t n = 0; n < volumes.size() && result == HttpDownloader::OK; ++n) {
    const std::string dest = cardPath(volumes[n].label);
    beginDownload(std::to_string(n + 1) + "/" + std::to_string(volumes.size()) + "  " + volumes[n].label);
    result = downloadFile(server.substr(0, root) + volumes[n].target, dest);
    if (result != HttpDownloader::OK) break;
    clearBookCache(dest);
    library::markLibraryIndexDirty();
  }
  finishDownload(result);
}

void ComicsActivity::downloadFinished(bool) { showVolumes(series); }

void ComicsActivity::activateIndex(const int index) {
  if (state != State::BROWSING || index < 0 || index >= static_cast<int>(rows.size())) return;
  app.clearTapFlash();
  const Row row = rows[index];
  switch (row.act) {
    case Act::OpenSeries:
      showVolumes(row.target);
      return;
    case Act::OpenServer:
      fetchNext = false;
      folder.clear();
      trail.clear();
      checkAndConnectWifi();
      return;
    case Act::Read:
      activityManager.goToReader(row.target);
      return;
    case Act::Next:
      fetchNext = true;
      checkAndConnectWifi();
      return;
    case Act::Clean: {
      auto confirm = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_COMICS_CLEAN), row.subtitle);
      if (!confirm) return;
      startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
        if (!result.isCancelled) {
          for (const auto& path : finished) {
            if (!removeBookFile(path)) LOG_ERR("COMIC", "Could not remove %s", path.c_str());
            RECENT_BOOKS.removeByPath(path);
          }
          library::markLibraryIndexDirty();
        }
        showVolumes(series);
      });
      return;
    }
    case Act::Folder:
      trail.push_back(folder);
      folder = row.target;
      browse(folder);
      return;
    case Act::Fetch: {
      // The one picked and those after it.
      std::vector<Row> volumes;
      for (size_t n = index; n < rows.size() && volumes.size() < BATCH; ++n)
        if (rows[n].act == Act::Fetch) volumes.push_back(rows[n]);
      series = comics::seriesOf(row.label);
      download(std::move(volumes));
      return;
    }
  }
}

void ComicsActivity::onBackButton() {
  if (view == View::Series && state == State::BROWSING) {
    shelf::leave(renderer, mappedInput);
  } else if (view == View::Server && state == State::BROWSING && !trail.empty()) {
    folder = trail.back();
    trail.pop_back();
    browse(folder);
  } else if (view == View::Volumes && state != State::BROWSING) {
    showVolumes(series);
  } else {
    showSeries();
  }
}

void ComicsActivity::buildScreen(UiScreen& screen) {
  pixelui::FontScope fonts(uiTarget, renderer);
  const char* title = view == View::Volumes && !series.empty() ? series.c_str() : tr(STR_COMICS_APP);
  pluginui::header(screen, title, toybox::headerStatus(renderer));
  if (buildStatusScreen(screen)) return;
  if (listItems.empty()) {
    listItems.reserve(rows.size());
    for (const auto& row : rows) {
      fui::ListItem item;
      item.label = row.label.c_str();
      item.subtitle = row.subtitle.empty() ? nullptr : row.subtitle.c_str();
      item.value = row.value.empty() ? nullptr : row.value.c_str();
      item.actionValue = static_cast<int16_t>(listItems.size());
      listItems.push_back(item);
    }
  }
  if (listItems.empty()) {
    screen.centeredText(tr(STR_NO_ENTRIES), screen.theme().bodyText);
    return;
  }
  fui::ListProps props;
  pluginui::styleRows(props, false);
  props.items = listItems.data();
  props.count = static_cast<uint16_t>(listItems.size());
  props.action = ACTION_ROW;
  props.inputMask = static_cast<uint16_t>(fui::InputTouch);
  props.valueInset = 8;
  syncListViewport(screen, props);
  pluginui::list(screen, props);
}

void ComicsActivity::drawFooter() {
  const bool browsing = state == State::BROWSING;
  const auto labels =
      mappedInput.mapLabels(state == State::DOWNLOADING ? tr(STR_CANCEL) : tr(STR_BACK),
                            browsing                ? tr(STR_OPEN)
                            : state == State::ERROR ? tr(STR_RETRY)
                                                    : "",
                            browsing ? tr(STR_DIR_UP) : "", browsing ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
