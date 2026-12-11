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
#include <esp_heap_caps.h>

#include "apps_local/google/GoogleRoots.h"
#include "RelayRoots.h"
#endif

namespace fui = freeink::ui;

// Small blocks into PSRAM while the app is open. The held messages and
// mentions are hundreds of short strings, each under the 4 KB line below which
// malloc() keeps to internal RAM, and a TLS handshake every minute wants tens
// of KB more of it. Internal RAM ran out and Wi-Fi's own small allocation on
// waking the radio (phy_track_pll_init) aborted (1.18.1). What needs internal
// or DMA memory asks for it by capability, so it is unaffected.
static void smallBlocksToPsram(const bool on) {
#if !defined(SIMULATOR)
  heap_caps_malloc_extmem_enable(on ? 64 : CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
#else
  (void)on;
#endif
}

static void logInternalRam(const char* when) {
#if !defined(SIMULATOR)
  LOG_INF("DISCORD", "%s: internal free %u, largest %u", when,
          static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
          static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
#else
  (void)when;
#endif
}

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

constexpr const char* kSeenFile = "/.crosspoint/discord-seen.txt";

// Today "14:05", before that "9/12": short enough for the end of a row.
std::string shortClock(int64_t at) {
  if (!at) return {};
  const time_t when = at, now = std::time(nullptr);
  tm local{}, today{};
  localtime_r(&when, &local);
  localtime_r(&now, &today);
  char text[16];
  if (local.tm_yday == today.tm_yday && local.tm_year == today.tm_year)
    std::snprintf(text, sizeof(text), "%02d:%02d", local.tm_hour, local.tm_min);
  else
    std::snprintf(text, sizeof(text), "%d/%d", local.tm_mday, local.tm_mon + 1);
  return text;
}

// Wrapped from the top of `box`, long words broken: the SDK's own layout, so
// what is drawn agrees with measureWrappedText. Returns the height used.
int drawWrapped(fui::DrawTarget& target, const fui::Rect box, const std::string& text, fui::TextStyle style) {
  if (text.empty()) return 0;
  const int height = fui::measureWrappedText(target, text.c_str(), style, box.width).height;
  fui::TextStyle line = style;
  line.maxLines = 1;
  fui::layoutText(target, fui::makeRect(box.x, box.y, box.width, height), text.c_str(), style,
                  [&](const char* run, const fui::Rect r) { target.text(r, run, line); });
  return height;
}

// The first line of `text`, cut to about `max` code points.
std::string firstLine(const std::string& text, size_t max) {
  std::string line = text.substr(0, text.find('\n'));
  std::string cut = discord::clean(line.c_str(), max);
  if (cut.size() < line.size()) cut += "...";
  return cut;
}

}  // namespace

std::unique_ptr<Activity> DiscordActivity::create(GfxRenderer& renderer, MappedInputManager& input) {
  return makeUniqueNoThrow<DiscordActivity>(renderer, input);
}

void DiscordActivity::onEnter() {
  smallBlocksToPsram(true);
  CatalogActivity::onEnter();
  app.on(ACTION_REPLY, &DiscordActivity::onReplyEvent, this);
  view = View::Mentions;
  std::string text;
  configured = Storage.exists(discord::kConfig) &&
               Storage.readFileToString("DISCORD", discord::kConfig, 4096, text) && discord::parseConfig(text, config);
  if (!configured) {
    status = "Put /discord.json on the card: the relay's url and this reader's key";
    show(false);
    return;
  }
  std::string seen;
  if (Storage.exists(kSeenFile) && Storage.readFileToString("DISCORD", kSeenFile, 64, seen)) {
    seen = seen.substr(0, seen.find_first_of("\r\n"));
    if (discord::idOk(seen)) seenId = seen;
  }
  seenAtOpen = seenId;  // what is newer stays marked while the app is open
  status = "Connecting";
  show(false);
  checkAndConnectWifi();
}

void DiscordActivity::onExit() {
  CatalogActivity::onExit();
  smallBlocksToPsram(false);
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
  if (!channelId.empty()) path += "&channelId=" + channelId;
  lastRead = millis();
  nextPoll = lastRead + config.poll * 1000UL;
  const int code = request("GET", path, "", answer);
  logInternalRam("read");
  const bool atBottom = nav.selected >= listCount() - 1;
  int added = 0;
  std::string next;
  if (code == 200 && (added = discord::merge(answer, messages, latest)) >= 0) {
    readOnce = true;
    JsonDocument doc;
    if (!deserializeJson(doc, answer) && doc["channel"].is<const char*>())
      channelName = discord::clean(doc["channel"].as<const char*>(), 48);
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
  const bool repaint =
      added > 0 || next.rfind("Checked", 0) != 0 || status.rfind("Checked", 0) != 0 || state != State::BROWSING;
  status = next;
  if (repaint && view == View::Channel) show(added > 0 && atBottom);
}

void DiscordActivity::fetchMentions() {
  std::string path = "/v1/mentions", answer;
  if (!mentionsLatest.empty()) path += "?after=" + mentionsLatest;
  nextMentions = millis() + config.poll * 1000UL;
  const int code = request("GET", path, "", answer);
  logInternalRam("mentions");
  const discord::Sweep before = sweep;
  int added = 0;
  std::string next;
  if (code == 200 && (added = discord::mergeMentions(answer, mentions, mentionsLatest, sweep)) >= 0) {
    mentionsOnce = true;
    JsonDocument doc;
    if (!deserializeJson(doc, answer) && doc["home"].is<const char*>())
      homeName = discord::clean(doc["home"].as<const char*>(), 48);
    if (channelId.empty() && channelName.empty()) channelName = homeName;
  } else {
    next = discord::errorCode(code, answer);
    LOG_ERR("DISCORD", "mentions failed: %d %s", code, next.c_str());
  }
  const bool swept = before.read != sweep.read || before.total != sweep.total;
  const bool repaint = added > 0 || next != mentionStatus || state != State::BROWSING || (swept && view == View::Mentions);
  mentionStatus = next;
  if (view == View::Mentions || view == View::Mention) markSeen();
  if (!repaint || view == View::Channel || view == View::Mention) {
    if (state != State::BROWSING) show(false);
    return;
  }
  // New ones go on top: keep the row the user was on.
  const int selected = static_cast<int>(nav.selected);
  const int select = view == View::Mentions && selected > 0 ? selected + added : selected;
  open(view, select);
}

// "@La" offers "@Lan Anh": the relay turns the name into a real tag on send.
void DiscordActivity::offerPeople(KeyboardEntryActivity& keyboard) {
  if (!peopleAsked) {
    peopleAsked = true;
    std::string answer;
    const int code = request("GET", "/v1/people", "", answer);
    if (code != 200 || !discord::parsePeople(answer, people)) LOG_ERR("DISCORD", "people: %d", code);
  }
  if (people.empty()) return;
  keyboard.setSuggester([this](const std::string& before) {
    KeyboardEntryActivity::Suggestions offer;
    const size_t at = discord::tagStart(before);
    if (at == std::string::npos) return offer;
    offer.start = at;
    for (auto& name : discord::suggestPeople(people, before.substr(at + 1))) offer.words.push_back("@" + name);
    return offer;
  });
}

void DiscordActivity::compose(const std::string& draft) {
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput,
                                               "Message to " + (channelName.empty() ? config.title : "#" + channelName),
                                               draft, 600);
  if (!keyboard) {
    LOG_ERR("DISCORD", "OOM: keyboard");
    return;
  }
  offerPeople(*keyboard);
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled) return show(true);
    const std::string text = discord::clean(std::get<KeyboardResult>(result.data).text.c_str(), discord::kMaxSend);
    if (text.find_first_not_of(" \n") == std::string::npos) return show(true);
    beginLoading();
    std::string answer;
    const int code = request("POST", "/v1/messages", discord::sendBody(text, channelId), answer);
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

// A reply to the mention on screen, in its own channel, shown as a reply there.
void DiscordActivity::reply(const std::string& draft) {
  if (shownMention >= static_cast<int>(mentions.size())) return;
  const discord::Mention target = mentionAt(shownMention);
  if (target.channelId.empty()) {
    mentionStatus = "This one came before replies: open its channel instead";
    return open(View::Mention, 0);
  }
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, "Reply to " + target.author, draft, 600);
  if (!keyboard) {
    LOG_ERR("DISCORD", "OOM: keyboard");
    return;
  }
  offerPeople(*keyboard);
  startActivityForResult(std::move(keyboard), [this, target](const ActivityResult& result) {
    if (result.isCancelled) return open(View::Mention, 0);
    const std::string text = discord::clean(std::get<KeyboardResult>(result.data).text.c_str(), discord::kMaxSend);
    if (text.find_first_not_of(" \n") == std::string::npos) return open(View::Mention, 0);
    beginLoading();
    std::string answer;
    const int code = request("POST", "/v1/messages", discord::sendBody(text, target.channelId, target.id), answer);
    if (code == 201) {
      mentionStatus = "Replied in #" + target.channel;
      open(View::Mention, 0);
    } else {
      mentionStatus = discord::errorCode(code, answer) + ": not sent";
      LOG_ERR("DISCORD", "reply failed: %d %s", code, mentionStatus.c_str());
      open(View::Mention, 0);
      reply(text);  // the draft is kept
    }
  });
}

void DiscordActivity::fetchChannels() {
  std::string answer;
  const int code = request("GET", "/v1/channels", "", answer);
  if (code == 200 && discord::parseChannels(answer, channels)) {
    channelsOnce = true;
    for (auto& c : channels)
      if (c.home && c.name.empty()) c.name = homeName.empty() ? config.title : homeName;
  } else {
    status = discord::errorCode(code, answer);
    LOG_ERR("DISCORD", "channels failed: %d %s", code, status.c_str());
  }
}

void DiscordActivity::openChannel(const std::string& id, const std::string& name) {
  if (id != channelId) {
    channelId = id;
    messages.clear();
    latest.clear();
    readOnce = false;
    status.clear();
  }
  channelName = name;
  open(View::Channel, 0);
  show(true);
  if (!readOnce && wifiConnected()) {
    // The relay takes one read every 3 seconds across channels.
    if (millis() - lastRead < 3200) delay(3200 - (millis() - lastRead));
    beginLoading();
    poll();
    if (state != State::BROWSING) show(true);
  }
}

void DiscordActivity::show(const bool toBottom) {
  {
    RenderLock lock(*this);
    closeRouting();  // taps must not land on the rows being replaced
    listItems.clear();
    state = State::BROWSING;
    if (view == View::Channel && (toBottom || !readOnce)) nav.requestSelection(listCount() - 1);
  }
  requestUpdate();
}

void DiscordActivity::markSeen() {
  if (mentions.empty() || (!seenId.empty() && !discord::newer(mentions.back().id, seenId))) return;
  seenId = mentions.back().id;
  if (!Storage.writeFile(kSeenFile, seenId.c_str())) LOG_ERR("DISCORD", "could not save %s", kSeenFile);
}

void DiscordActivity::open(const View next, const int select) {
  if (next == View::Mentions) markSeen();
  {
    RenderLock lock(*this);
    closeRouting();
    listItems.clear();
    view = next;
    state = State::BROWSING;
    nav.requestSelection(std::max(0, std::min(select, listCount() - 1)));
  }
  requestUpdate();
}

void DiscordActivity::step(const int by) {
  const int count = static_cast<int>(mentions.size());
  const int next = shownMention + by;
  if (next < 0 || next >= count) return;
  shownMention = next;
  open(View::Mention, 0);
}

int DiscordActivity::unseen() const {
  int count = 0;
  // Against what was seen when the app opened: the list marks those rows NEW.
  for (auto it = mentions.rbegin(); it != mentions.rend() && (seenAtOpen.empty() || discord::newer(it->id, seenAtOpen)); ++it)
    ++count;
  return count;
}

void DiscordActivity::startBrowse() {
  beginLoading();
  fetchMentions();
  if (state != State::BROWSING) show(false);
}

void DiscordActivity::wifiSelectionCancelled() {
  status = mentionStatus = "No Wi-Fi";
  show(false);
}

bool DiscordActivity::handleCustomInput() {
  const auto due = [](unsigned long at) { return static_cast<long>(millis() - at) >= 0; };
  if (configured && state == State::BROWSING && wifiConnected()) {
    if (view == View::Channel && readOnce && due(nextPoll))
      poll();
    else if (view != View::Channel && mentionsOnce && due(nextMentions))
      fetchMentions();
  }
  if (view == View::Mention && state == State::BROWSING) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      if (!wifiConnected()) {
        checkAndConnectWifi();
        return true;
      }
      reply();
      return true;
    }
    const auto swipe = mappedInput.wasSwipe();
    if (swipe == MappedInputManager::SwipeDir::Left || mappedInput.wasPressed(MappedInputManager::Button::NavNext)) {
      step(1);
      return true;
    }
    if (!mappedInput.wasReleased(MappedInputManager::Button::Back) &&
        (swipe == MappedInputManager::SwipeDir::Right ||
         mappedInput.wasPressed(MappedInputManager::Button::NavPrevious))) {
      step(-1);
      return true;
    }
  }
  return CatalogActivity::handleCustomInput();
}

int DiscordActivity::listCount() const {
  if (state != State::BROWSING) return 0;
  switch (view) {
    case View::Channels:
      return std::max<int>(1, static_cast<int>(channels.size()));
    case View::Channel:
      return static_cast<int>(messages.size()) + 1;
    case View::Mentions:
      return 1 + std::max<int>(1, static_cast<int>(mentions.size()));
    case View::Mention:
      return 0;
  }
  return 0;
}

void DiscordActivity::activateIndex(const int index) {
  if (state != State::BROWSING || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  if (!configured) return;

  if (view == View::Channels) {
    if (index >= static_cast<int>(channels.size())) return;
    shownChannel = index;
    const auto& c = channels[index];
    return openChannel(c.home ? "" : c.id, c.name);
  }
  if (view == View::Mentions) {
    if (index == 0) {
      if (!wifiConnected()) return checkAndConnectWifi();
      beginLoading();
      fetchChannels();
      return open(View::Channels, 0);
    }
    if (index - 1 >= static_cast<int>(mentions.size())) return;
    shownMention = index - 1;
    return open(View::Mention, 0);
  }
  if (view != View::Channel || index != static_cast<int>(messages.size())) return;
  if (!wifiConnected()) return checkAndConnectWifi();
  compose();
}

void DiscordActivity::onBackButton() {
  if (state != State::BROWSING) return show(false);
  switch (view) {
    case View::Mentions:
      return shelf::leave(renderer, mappedInput);
    case View::Channel:
      return open(View::Channels, shownChannel);
    case View::Channels:
      return open(View::Mentions, 0);
    case View::Mention:
      return open(View::Mentions, shownMention + 1);
  }
}

// The message it answers in a frame on top, then the message itself, larger.
void DiscordActivity::buildMention(UiScreen& screen) {
  const auto& m = mentionAt(shownMention);
  const fui::Rect body = screen.body();
  auto& target = screen.target();
  constexpr int kButton = 60;
  const int left = body.x + 4, width = body.width - 8, bottom = body.bottom() - kButton - 14;
  // The reply button, always at the bottom: one tap from reading to answering.
  fui::ButtonProps answer;
  replyLabel = "Reply to " + m.author;
  answer.label = replyLabel.c_str();
  answer.action = ACTION_REPLY;
  screen.button(answer, fui::makeRect(left, body.bottom() - kButton - 4, width, kButton));
  int y = body.y + 10;

  const std::string when = clock(m.at);
  std::string where = "#" + m.channel + (when.empty() ? "" : "  ·  " + when);
  if (!mentionStatus.empty() && mentionStatus != "Checking") where += "  ·  " + mentionStatus;
  fui::TextStyle small;
  small.font = pixelui::kSmall;
  small.maxLines = 1;
  target.text(fui::makeRect(left, y, width, target.lineHeight(small.font)), where.c_str(), small);
  y += target.lineHeight(small.font) + 10;

  if (m.hasParent) {
    constexpr int pad = 12;
    fui::TextStyle who = small;
    who.bold = true;
    const char* title = m.parentAuthor.empty() ? "The message it answers could not be read" : m.parentAuthor.c_str();
    fui::TextStyle quote = small;
    quote.maxLines = 7;
    const int inner = width - 2 * pad;
    const int titleHeight = target.lineHeight(small.font);
    const int quoteHeight =
        m.parentText.empty() ? 0 : fui::measureWrappedText(target, m.parentText.c_str(), quote, inner).height;
    const int boxHeight = 2 * pad + titleHeight + (quoteHeight ? 4 + quoteHeight : 0);
    target.stroke(fui::makeRect(left, y, width, boxHeight), fui::Paint::solid(fui::Color::Black), 2, 8);
    target.text(fui::makeRect(left + pad, y + pad, inner, titleHeight), title, who);
    if (quoteHeight) drawWrapped(target, fui::makeRect(left + pad, y + pad + titleHeight + 4, inner, quoteHeight), m.parentText, quote);
    y += boxHeight + 16;
  }

  fui::TextStyle author;
  author.font = pixelui::kBody;
  author.bold = true;
  const std::string by = m.author + (m.reply ? "  answered you" : "  tagged you");
  const int authorHeight = target.lineHeight(author.font);
  target.text(fui::makeRect(left, y, width, authorHeight), by.c_str(), author);
  y += authorHeight + 6;

  fui::TextStyle text;
  text.font = pixelui::kBody;
  const int lines = (bottom - y) / std::max<int>(1, target.lineHeight(text.font));
  text.maxLines = static_cast<uint8_t>(std::max(1, std::min(16, lines)));
  drawWrapped(target, fui::makeRect(left, y, width, bottom - y), m.text, text);
}

void DiscordActivity::onReplyEvent(const freeink::ui::ActionEvent&, void* user) {
  auto* self = static_cast<DiscordActivity*>(user);
  if (self->view != View::Mention || self->state != State::BROWSING) return;
  self->app.clearTapFlash();
  if (!self->wifiConnected()) return self->checkAndConnectWifi();
  self->reply();
}

void DiscordActivity::buildScreen(UiScreen& screen) {
  pixelui::FontScope fonts(uiTarget, renderer, true);
  char title[48] = "Discord";
  if (view == View::Channel && configured)
    std::snprintf(title, sizeof(title), "%s", channelName.empty() ? config.title.c_str() : ("#" + channelName).c_str());
  if (view == View::Mentions) {
    const int fresh = unseen();
    if (fresh) std::snprintf(title, sizeof(title), "Mentions  (%d new)", fresh);
    else std::snprintf(title, sizeof(title), "Mentions");
  }
  if (view == View::Channels) std::snprintf(title, sizeof(title), "Channels");
  if (view == View::Mention)
    std::snprintf(title, sizeof(title), "%d of %d", shownMention + 1, static_cast<int>(mentions.size()));
  pluginui::header(screen, title, toybox::headerStatus(renderer));
  if (buildStatusScreen(screen)) return;
  if (view == View::Mention) {
    if (shownMention < static_cast<int>(mentions.size())) buildMention(screen);
    return;
  }
  fui::ListProps props;
  pluginui::styleRows(props, false);
  props.labelText.bold = true;
  props.labelText.maxLines = 1;
  props.subtitleText.maxLines = 14;
  if (listItems.empty()) {
    labels.clear();
    subtitles.clear();
    if (view == View::Channels) {
      const int count = static_cast<int>(channels.size());
      labels.assign(std::max(1, count), std::string());
      times.assign(std::max(1, count), std::string());
      subtitles.clear();
      for (int n = 0; n < count; ++n) {
        labels[n] = "#" + channels[n].name + (channels[n].home ? "  (home)" : "");
        times[n] = shortClock(channels[n].at);
        fui::ListItem item;
        item.label = labels[n].c_str();
        if (!times[n].empty()) item.value = times[n].c_str();
        item.actionValue = static_cast<int16_t>(n);
        listItems.push_back(item);
      }
      if (!count) {
        labels[0] = channelsOnce ? "No channels yet" : status.empty() ? "Checking" : status;
        fui::ListItem item;
        item.label = labels[0].c_str();
        listItems.push_back(item);
      }
    } else if (view == View::Mentions) {
      const int count = static_cast<int>(mentions.size());
      // Row 0 leads to the channels; the mentions follow, newest first.
      labels.assign(1 + std::max(1, count), std::string());
      subtitles.assign(1 + std::max(1, count), std::string());
      times.assign(1 + std::max(1, count), std::string());
      labels[0] = "Channels";
      subtitles[0] = (homeName.empty() ? config.title : "#" + homeName) + " and every channel the bot can read";
      if (sweep.total > 0 && sweep.read < sweep.total)
        subtitles[0] += "\nLooking for mentions: " + std::to_string(sweep.read) + " of " + std::to_string(sweep.total);
      {
        fui::ListItem item;
        item.label = labels[0].c_str();
        item.subtitle = subtitles[0].c_str();
        item.value = ">";
        item.actionValue = 0;
        listItems.push_back(item);
      }
      for (int n = 0; n < count; ++n) {
        const auto& m = mentionAt(n);
        labels[n + 1] = m.author + "  ·  #" + m.channel;
        if (seenAtOpen.empty() || discord::newer(m.id, seenAtOpen)) labels[n + 1] = "NEW  " + labels[n + 1];
        times[n + 1] = shortClock(m.at);
        std::string& sub = subtitles[n + 1];
        if (m.hasParent)
          sub = "> " + (m.parentAuthor.empty() ? std::string("(not readable)")
                                               : m.parentAuthor + ": " + firstLine(m.parentText, 70)) +
                "\n";
        // A preview: one run of text, so a cut line never ends on a line break.
        std::string flat = m.text;
        std::replace(flat.begin(), flat.end(), '\n', ' ');
        sub += flat;
      }
      for (int n = 0; n < count; ++n) {
        fui::ListItem item;
        item.label = labels[n + 1].c_str();
        item.subtitle = subtitles[n + 1].c_str();
        if (!times[n + 1].empty()) item.value = times[n + 1].c_str();
        item.actionValue = static_cast<int16_t>(n + 1);
        listItems.push_back(item);
      }
      if (!count) {
        labels[1] = mentionsOnce ? "No mentions yet" : "Checking";
        subtitles[1] = !mentionStatus.empty() ? mentionStatus
                       : sweep.read < sweep.total
                           ? "Looking through channels: " + std::to_string(sweep.read) + " of " +
                                 std::to_string(sweep.total)
                           : "Tags and replies to you, from every channel the bot can read";
        fui::ListItem item;
        item.label = labels[1].c_str();
        item.subtitle = subtitles[1].c_str();
        item.actionValue = 1;
        listItems.push_back(item);
      }
      props.subtitleText.maxLines = 5;
    } else {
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
  }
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
  const char* confirm = !browsing ? "" : view == View::Mention ? "Reply" : tr(STR_SELECT);
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), confirm,
                                            browsing ? tr(STR_DIR_UP) : "", browsing ? tr(STR_DIR_DOWN) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
