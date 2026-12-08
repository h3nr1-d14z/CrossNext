#include "PricesActivity.h"

#include <HalGPIO.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <ctime>

#include "MappedInputManager.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "apps_local/Shelf.h"
#include "apps_local/plugins/PluginCatalogScreen.h"
#include "apps_local/ui/PixelMenuTheme.h"
#include "components/CatalogScreens.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr const char* kFull = "Four at most: remove one first";
}

std::unique_ptr<Activity> PricesActivity::create(GfxRenderer& renderer, MappedInputManager& input) {
  return makeUniqueNoThrow<PricesActivity>(renderer, input);
}

void PricesActivity::onEnter() {
  CatalogActivity::onEnter();
  show();
}

void PricesActivity::show(const char* message) {
  const auto items = prices::load();
  std::vector<Row> content;
  int64_t newest = 0;
  for (const auto& item : items) newest = std::max(newest, item.at);
  std::string when = "Checked every three hours";
  if (newest) {
    const time_t at = newest;
    tm local{};
    localtime_r(&at, &local);
    char text[48];
    std::snprintf(text, sizeof(text), "Last updated %02d:%02d, %d/%d", local.tm_hour, local.tm_min, local.tm_mday,
                  local.tm_mon + 1);
    when = text;
  }
  content.push_back({Act::Update, "Update now", message ? message : when, "", ""});
  for (const auto& item : items) {
    std::string value = item.days.empty() ? "no price yet" : prices::priceText(item.id, item.days.back());
    const std::string change = prices::changeText(item.days);
    if (!change.empty()) value += "  " + change;
    content.push_back({Act::Remove, prices::nameOf(item.id, false), "On the sleep screen, tap to remove", value, item.id});
  }
  content.push_back({Act::Type, "Add a Vietnamese stock", "By its code, such as FPT", ">", "s"});
  content.push_back({Act::Type, "Add a coin", "By its code, such as DOGE", ">", "c"});
  for (const auto& known : prices::kKnown)
    if (std::none_of(items.begin(), items.end(), [&](const auto& item) { return item.id == known.id; }))
      content.push_back({Act::Add, known.app, "", "+", known.id});
  {
    RenderLock lock(*this);
    closeRouting();  // taps must not land on the rows being replaced
    listItems.clear();
    rows = std::move(content);
    nav.reset();
    state = State::BROWSING;
  }
  requestUpdate();
}

// Runs once Wi-Fi is up.
void PricesActivity::startBrowse() {
  beginLoading();
  const int64_t now = std::time(nullptr);
  prices::run(now, [] {
    gpio.update();
    return gpio.isPressed(HalGPIO::BTN_POWER);
  });
  const auto items = prices::load();
  const bool all = std::all_of(items.begin(), items.end(), [now](const auto& item) { return item.at == now; });
  show(all ? nullptr : "Some prices did not load");
}

void PricesActivity::add(const std::string& id) {
  auto items = prices::load();
  if (std::any_of(items.begin(), items.end(), [&](const auto& item) { return item.id == id; })) return show();
  if (items.size() >= prices::kMaxPicked) return show(kFull);
  items.push_back({id});
  show(prices::pick(items) ? "Added. Tap here for its price" : "Could not save to the card");
}

void PricesActivity::type(const char source) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput,
                                                           source == 's' ? "Stock code" : "Coin code", "", 10);
  if (!keyboard) {
    LOG_ERR("PRICE", "OOM: keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this, source](const ActivityResult& result) {
    if (result.isCancelled) return show();
    const std::string id = prices::customId(source, std::get<KeyboardResult>(result.data).text);
    if (id.empty()) return show("A code has only letters and digits");
    add(id);
  });
}

void PricesActivity::activateIndex(const int index) {
  if (state != State::BROWSING || index < 0 || index >= static_cast<int>(rows.size())) return;
  app.clearTapFlash();
  const Row row = rows[index];
  switch (row.act) {
    case Act::Update:
      checkAndConnectWifi();
      return;
    case Act::Remove: {
      auto items = prices::load();
      items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& item) { return item.id == row.target; }),
                  items.end());
      show(prices::pick(items) ? nullptr : "Could not save to the card");
      return;
    }
    case Act::Add:
      add(row.target);
      return;
    case Act::Type:
      if (prices::load().size() >= prices::kMaxPicked)
        show(kFull);
      else
        type(row.target[0]);
      return;
  }
}

void PricesActivity::onBackButton() {
  if (state == State::BROWSING)
    shelf::leave(renderer, mappedInput);
  else
    show();
}

void PricesActivity::buildScreen(UiScreen& screen) {
  pixelui::FontScope fonts(uiTarget, renderer);
  pluginui::header(screen, "Prices", toybox::headerStatus(renderer));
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

void PricesActivity::drawFooter() {
  const bool browsing = state == State::BROWSING;
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), browsing ? tr(STR_SELECT) : "",
                                            browsing ? tr(STR_DIR_UP) : "", browsing ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
