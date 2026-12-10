#include "DiscordActivity.h"

#include <Arduino.h>
#include <HalGPIO.h>
#include <HalStorage.h>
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
#include "components/UITheme.h"
#include "network/HttpDownloader.h"
#if defined(SIMULATOR)
#include <cstdio>
#include <cstdlib>
#else
#include <SecureHttpClient.h>

#include "apps_local/google/GoogleRoots.h"
#include "RelayRoots.h"
#endif

namespace fui = freeink::ui;

namespace {
constexpr size_t kMaxAnswer = 96 * 1024;  // 50 messages of 500 characters
constexpr unsigned long kReadGapMs = 16000;  // the relay takes one read every 15 seconds

bool powerPressed() {
  gpio.update();
  return gpio.isPressed(HalGPIO::BTN_POWER);
}

std::string clock(int64_t at) {
  if (!at) return {};
  const time_t when = at, now = std::time(nullptr);
  tm local{}, today{};
  localtime_r(&when, &local);
  localtime_r(&now, &today);
  char text[24];
  if (local.tm_yday == today.tm_yday && local.tm_year == today.tm_year)
    std::snprintf(text, sizeof(text), "%02d:%02d", local.tm_hour, local.tm_min);
  else
    std::snprintf(text, sizeof(text), "%d/%d %02d:%02d", local.tm_mday, local.tm_mon + 1, local.tm_hour, local.tm_min);
  return text;
}

}  // namespace

std::unique_ptr<Activity> DiscordActivity::create(GfxRenderer& renderer, MappedInputManager& input) {
  return makeUniqueNoThrow<DiscordActivity>(renderer, input);
}

void DiscordActivity::onEnter() {
  CatalogActivity::onEnter();
  std::string text;
  configured = Storage.exists(discord::kConfig) &&
               Storage.readFileToString("DISCORD", discord::kConfig, 4096, text) && discord::parseConfig(text, config);
  if (!configured) {
    status = "Put /discord.json on the card: the relay's url and this reader's key";
    show(false);
    return;
  }
  status = "Connecting";
  show(false);
  checkAndConnectWifi();
}

// The HTTP status, or 0 without an answer. Certificates are always checked.
int DiscordActivity::request(const char* method, const std::string& path, const std::string& body,
                             std::string& answer) {
  const std::string url = config.url + path;
#if defined(SIMULATOR)
  // The simulator runs on a computer: curl stands in for the TLS client.
  const std::string dir = std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp";
  const std::string bodyFile = dir + "/crossnext-discord-body", outFile = dir + "/crossnext-discord-out";
  if (FILE* f = std::fopen(bodyFile.c_str(), "wb")) {
    std::fwrite(body.data(), 1, body.size(), f);
    std::fclose(f);
  }
  const std::string command = "curl -s -m 15 -o '" + outFile + "' -w '%{http_code}' -X " + method +
                              " -H 'Authorization: Bearer " + config.key + "' -H 'Content-Type: application/json'" +
                              (body.empty() ? "" : " --data-binary @'" + bodyFile + "'") + " '" + url + "'";
  int code = 0;
  if (FILE* p = popen(command.c_str(), "r")) {
    if (std::fscanf(p, "%d", &code) != 1) code = 0;
    pclose(p);
  }
  if (FILE* f = std::fopen(outFile.c_str(), "rb")) {
    char chunk[1024];
    for (size_t n; (n = std::fread(chunk, 1, sizeof(chunk), f)) > 0 && answer.size() < kMaxAnswer;) answer.append(chunk, n);
    std::fclose(f);
  }
  return code;
#else
  static const std::string roots = std::string(kIsrgRoots) + googlesync::kRoots;
  freeink::SecureHttpClient http;
  http.setCACert(roots.c_str());
  http.setTimeout(15000);
  http.setReuse(false);
  http.setUserAgent("CrossNext");
  if (!http.begin(url)) return 0;
  http.addHeader("Authorization", "Bearer " + config.key);
  http.addHeader("Accept", "application/json");
  if (!body.empty()) http.addHeader("Content-Type", "application/json");
  const int code = http.sendRequest(
      method, reinterpret_cast<const uint8_t*>(body.data()), body.size(),
      [&answer](const uint8_t* data, size_t len) {
        if (answer.size() + len > kMaxAnswer) return false;
        answer.append(reinterpret_cast<const char*>(data), len);
        return true;
      },
      powerPressed);
  return code > 0 ? code : 0;
#endif
}

void DiscordActivity::poll() {
  std::string path = "/v1/messages?limit=50", answer;
  if (!latest.empty()) path += "&after=" + latest;
  lastRead = millis();
  nextPoll = lastRead + config.poll * 1000UL;
  const int code = request("GET", path, "", answer);
  const bool atBottom = nav.selected >= listCount() - 1;
  int added = 0;
  std::string next;
  if (code == 200 && (added = discord::merge(answer, messages, latest)) >= 0) {
    readOnce = true;
    tm local{};
    const time_t now = std::time(nullptr);
    localtime_r(&now, &local);
    char text[32];
    std::snprintf(text, sizeof(text), "Checked %02d:%02d", local.tm_hour, local.tm_min);
    next = text;
  } else {
    next = discord::errorCode(code, answer);
    LOG_ERR("DISCORD", "read failed: %d %s", code, next.c_str());
  }
  // Repaint only for something new to show.
  if (added > 0 || next.rfind("Checked", 0) != 0 || status.rfind("Checked", 0) != 0 || state != State::BROWSING) {
    status = next;
    show(added > 0 && atBottom);
  } else {
    status = next;
  }
}

void DiscordActivity::compose(const std::string& draft) {
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, "Message to " + config.title, draft, 600);
  if (!keyboard) {
    LOG_ERR("DISCORD", "OOM: keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled) return show(true);
    const std::string text = discord::clean(std::get<KeyboardResult>(result.data).text.c_str(), discord::kMaxSend);
    if (text.find_first_not_of(" \n") == std::string::npos) return show(true);
    beginLoading();
    std::string answer;
    const int code = request("POST", "/v1/messages", discord::sendBody(text), answer);
    if (code == 201) {
      status = "Sent";
      // The new message comes back with the next read.
      nextPoll = std::max(millis(), lastRead + kReadGapMs);
      show(true);
    } else {
      status = discord::errorCode(code, answer) + ": not sent";
      LOG_ERR("DISCORD", "send failed: %d %s", code, status.c_str());
      show(true);
      compose(text);  // the draft is kept
    }
  });
}

void DiscordActivity::show(const bool toBottom) {
  {
    RenderLock lock(*this);
    closeRouting();  // taps must not land on the rows being replaced
    listItems.clear();
    state = State::BROWSING;
    if (toBottom || !readOnce) nav.requestSelection(listCount() - 1);
  }
  requestUpdate();
}

void DiscordActivity::startBrowse() {
  beginLoading();
  poll();
}

void DiscordActivity::wifiSelectionCancelled() {
  status = "No Wi-Fi";
  show(false);
}

bool DiscordActivity::handleCustomInput() {
  if (configured && state == State::BROWSING && readOnce && static_cast<long>(millis() - nextPoll) >= 0 &&
      wifiConnected())
    poll();
  return CatalogActivity::handleCustomInput();
}

int DiscordActivity::listCount() const {
  return state == State::BROWSING ? static_cast<int>(messages.size()) + 1 : 0;
}

void DiscordActivity::activateIndex(const int index) {
  if (state != State::BROWSING || index != static_cast<int>(messages.size())) return;
  app.clearTapFlash();
  if (!configured) return;
  if (!wifiConnected()) return checkAndConnectWifi();
  compose();
}

void DiscordActivity::onBackButton() {
  if (state == State::BROWSING)
    shelf::leave(renderer, mappedInput);
  else
    show(false);
}

void DiscordActivity::buildScreen(UiScreen& screen) {
  pixelui::FontScope fonts(uiTarget, renderer, true);
  pluginui::header(screen, configured ? config.title.c_str() : "Discord", toybox::headerStatus(renderer));
  if (buildStatusScreen(screen)) return;
  if (listItems.empty()) {
    labels.clear();
    labels.reserve(messages.size());
    for (const auto& m : messages) {
      const std::string when = clock(m.at);
      labels.push_back(when.empty() ? m.author : m.author + "  ·  " + when);
    }
    listItems.reserve(messages.size() + 1);
    for (size_t n = 0; n < messages.size(); ++n) {
      fui::ListItem item;
      item.label = labels[n].c_str();
      item.subtitle = messages[n].text.empty() ? nullptr : messages[n].text.c_str();
      item.actionValue = static_cast<int16_t>(n);
      listItems.push_back(item);
    }
    fui::ListItem write;
    write.label = configured ? "Write a message" : "Not set up";
    write.subtitle = status.c_str();
    write.value = configured ? "+" : nullptr;
    write.actionValue = static_cast<int16_t>(messages.size());
    listItems.push_back(write);
  }
  fui::ListProps props;
  pluginui::styleRows(props, false);
  props.subtitleText.maxLines = 14;
  props.labelText.bold = true;
  props.labelText.maxLines = 1;
  props.items = listItems.data();
  props.count = static_cast<uint16_t>(listItems.size());
  props.action = ACTION_ROW;
  props.inputMask = static_cast<uint16_t>(fui::InputTouch);
  props.valueInset = 8;
  syncListViewport(screen, props);
  pluginui::list(screen, props);
}

void DiscordActivity::drawFooter() {
  const bool browsing = state == State::BROWSING;
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), browsing ? tr(STR_SELECT) : "",
                                            browsing ? tr(STR_DIR_UP) : "", browsing ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
