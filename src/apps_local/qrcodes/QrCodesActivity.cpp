#include "QrCodesActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <qrcode.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "apps_local/Shelf.h"
#include "apps_local/plugins/PluginCatalogScreen.h"
#include "apps_local/ui/PixelMenuTheme.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

namespace {
constexpr const char* kPath = "/qr.txt";
constexpr const char* kTemp = "/qr.txt.tmp";
constexpr size_t kMaxFile = 32768;
constexpr const char* kHead[] = {"# MB 0123456789 Note", "# Home Wi-Fi = WIFI:T:WPA;S:name;P:password;;"};
constexpr const char* kNotSaved = "Could not save to the card";

// Dark on light even in night mode, with the empty border scanners need.
bool drawCode(const GfxRenderer& renderer, const fui::Rect box, const std::string& payload) {
  const int version = qrcodes::versionFor(payload);
  if (!version) return false;
  auto modules = makeUniqueNoThrow<uint8_t[]>(qrcode_getBufferSize(version));
  if (!modules) return false;
  QRCode code;
  if (qrcode_initText(&code, modules.get(), version, ECC_MEDIUM, payload.c_str()) != 0) return false;
  const int px = std::min(box.width, box.height) / (code.size + 8);
  if (px < 2) return false;
  const bool dark = !renderer.isOutputInverted();
  const int side = px * (code.size + 8);
  const int left = box.x + (box.width - side) / 2, top = box.y + (box.height - side) / 2;
  renderer.fillRect(left, top, side, side, !dark);
  for (int y = 0; y < code.size; ++y)
    for (int x = 0; x < code.size; ++x)
      if (qrcode_getModule(&code, x, y)) renderer.fillRect(left + px * (x + 4), top + px * (y + 4), px, px, dark);
  return true;
}
}  // namespace

std::unique_ptr<Activity> QrCodesActivity::create(GfxRenderer& renderer, MappedInputManager& input) {
  return makeUniqueNoThrow<QrCodesActivity>(renderer, input);
}

void QrCodesActivity::onEnter() {
  UiListActivity::onEnter();
  app.on(
      ACTION_TOP, [](const fui::ActionEvent&, void* self) { static_cast<QrCodesActivity*>(self)->toTop(); }, this);
  app.on(
      ACTION_REMOVE, [](const fui::ActionEvent&, void* self) { static_cast<QrCodesActivity*>(self)->remove(); }, this);
  open(View::List);
}

void QrCodesActivity::load() {
  lines.clear();
  std::string text;
  readable = !Storage.exists(kPath) || Storage.readFileToString("QR", kPath, kMaxFile, text);
  if (readable) lines = qrcodes::splitLines(text);
  entries = qrcodes::parse(lines);
}

bool QrCodesActivity::save(const std::vector<std::string>& content) {
  if (!readable) return false;  // never replace a list that could not be read
  std::string text;
  if (lines.empty())
    for (const char* line : kHead) text.append(line).append("\n");
  for (const auto& line : content) text.append(line).append("\n");
  if (text.size() <= kMaxFile && Storage.writeFile(kTemp, text.c_str()) && Storage.replaceFile(kTemp, kPath))
    return true;
  LOG_ERR("QR", "could not write %s", kPath);
  return false;
}

void QrCodesActivity::open(const View next, const int index, const char* note) {
  {
    RenderLock lock(*this);
    closeRouting();  // taps must not land on the rows being replaced
    app.clearTapFlash();
    listItems.clear();
    if (next != View::Banks) load();
    message = !readable ? "Could not read /qr.txt" : note ? note : "";
    view = next == View::Code && entries.empty() ? View::List : next;
    shown = entries.empty() ? 0 : std::clamp(index, 0, static_cast<int>(entries.size()) - 1);
    nav.reset();
    if (view == View::List) nav.requestSelection(shown);
  }
  requestUpdate();
}

void QrCodesActivity::step(const int by) {
  const int count = static_cast<int>(entries.size());
  if (count > 1) open(View::Code, (shown + by + count) % count);
}

void QrCodesActivity::askAccount(const int bank, const std::string& typed, const char* title) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(
      renderer, mappedInput, title ? title : std::string(qrcodes::kBanks[bank].name) + " account number", typed, 30,
      InputType::Plain);
  if (!keyboard) {
    LOG_ERR("QR", "OOM: keyboard");
    return;
  }
  keyboard->startOnNumbers();
  startActivityForResult(std::move(keyboard), [this, bank](const ActivityResult& result) {
    if (result.isCancelled) return open(View::Banks);
    std::string account = std::get<KeyboardResult>(result.data).text;
    account.erase(std::remove(account.begin(), account.end(), ' '), account.end());
    if (!qrcodes::validAccount(account)) return askAccount(bank, account, "Only letters and digits, 19 at most");
    askNote(bank, account);
  });
}

void QrCodesActivity::askNote(const int bank, const std::string& account) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, "Note, can be empty", "", 40);
  if (!keyboard) {
    LOG_ERR("QR", "OOM: keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this, bank, account](const ActivityResult& result) {
    if (result.isCancelled) return open(View::Banks);
    std::string note = qrcodes::trim(std::get<KeyboardResult>(result.data).text);
    // Both would change how the line reads: see parseLine().
    std::replace(note.begin(), note.end(), '=', '-');
    if (!note.empty() && note[0] >= '0' && note[0] <= '9') note.insert(0, "- ");
    append(std::string(qrcodes::kBanks[bank].code) + " " + account + (note.empty() ? "" : " " + note));
  });
}

void QrCodesActivity::askWifiName(const std::string& typed, const char* title) {
  // Plain: no Telex, a network name is typed as it is spelled.
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, title ? title : "Wi-Fi network name",
                                                           typed, 32, InputType::Plain);
  if (!keyboard) {
    LOG_ERR("QR", "OOM: keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    if (result.isCancelled) return open(View::List, static_cast<int>(entries.size()) + 1);
    const std::string name = std::get<KeyboardResult>(result.data).text;
    if (qrcodes::trim(name).empty() || name.size() > 32) return askWifiName(name, "A name, 32 characters at most");
    askWifiPassword(name);
  });
}

void QrCodesActivity::askWifiPassword(const std::string& name, const std::string& typed, const char* title) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(
      renderer, mappedInput, title ? title : "Password, empty if open", typed, 63, InputType::Password);
  if (!keyboard) {
    LOG_ERR("QR", "OOM: keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this, name](const ActivityResult& result) {
    if (result.isCancelled) return open(View::List, static_cast<int>(entries.size()) + 1);
    const std::string password = std::get<KeyboardResult>(result.data).text;
    if (!password.empty() && password.size() < 8) return askWifiPassword(name, password, "8 to 63 characters");
    append(qrcodes::wifiLine(name, password));
  });
}

void QrCodesActivity::append(const std::string& line) {
  auto content = lines;
  content.push_back(line);
  const int last = static_cast<int>(entries.size());
  if (save(content))
    open(View::Code, last);
  else
    open(View::List, 0, kNotSaved);
}

void QrCodesActivity::toTop() {
  if (view != View::Code || shown <= 0 || shown >= static_cast<int>(entries.size())) return;
  auto content = lines;
  const size_t from = entries[shown].line, to = entries[0].line;
  std::rotate(content.begin() + to, content.begin() + from, content.begin() + from + 1);
  if (save(content))
    open(View::List, 0, nullptr);
  else
    open(View::List, shown, kNotSaved);
}

void QrCodesActivity::remove() {
  if (view != View::Code || shown >= static_cast<int>(entries.size())) return;
  const auto& entry = entries[shown];
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, "Remove this code?",
                                                         entry.title + " " + entry.detail, tr(STR_CANCEL), "Remove");
  if (!confirm) {
    LOG_ERR("QR", "OOM: confirmation");
    return;
  }
  app.clearTapFlash();
  startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
    if (result.isCancelled) return open(View::Code, shown);
    auto content = lines;
    content.erase(content.begin() + entries[shown].line);
    open(View::List, shown, save(content) ? nullptr : kNotSaved);
  });
}

bool QrCodesActivity::handleCustomInput() {
  if (view != View::Code) return false;
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Left || mappedInput.wasPressed(MappedInputManager::Button::NavNext)) {
    step(1);
    return true;
  }
  // The back gesture is a right swipe from the edge, and arrives as Back.
  if (!mappedInput.wasReleased(MappedInputManager::Button::Back) &&
      (swipe == MappedInputManager::SwipeDir::Right ||
       mappedInput.wasPressed(MappedInputManager::Button::NavPrevious))) {
    step(-1);
    return true;
  }
  return false;
}

int QrCodesActivity::listCount() const {
  return view == View::List ? static_cast<int>(entries.size()) + 2 : view == View::Banks ? qrcodes::kBankCount : 0;
}

void QrCodesActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  if (view == View::Banks)
    askAccount(index);
  else if (index < static_cast<int>(entries.size()))
    open(View::Code, index);
  else if (!readable)
    return;
  else if (index == static_cast<int>(entries.size()))
    open(View::Banks);
  else
    askWifiName();
}

void QrCodesActivity::onBackButton() {
  if (view == View::List)
    shelf::leave(renderer, mappedInput);
  else
    open(View::List, shown);
}

void QrCodesActivity::buildCode(UiScreen& screen) {
  const auto& entry = entries[shown];
  const fui::Rect body = screen.body();
  auto& target = screen.target();
  const auto line = [&](int y, int height, const std::string& text, fui::FontId font) {
    pixelui::text(target, fui::makeRect(body.x, y, body.width, height), text.c_str(), font, fui::Color::Black,
                  fui::TextAlign::Center);
  };
  // The whole screen width: bigger squares scan from further away.
  const int width = screen.device().width;
  const auto box = fui::makeRect(0, body.y, width, width);
  if (entry.payload.empty() || !drawCode(renderer, box, entry.payload)) {
    line(body.y + width / 2 - 20, 40, entry.payload.empty() ? "No code" : "Too long for a QR code", pixelui::kBody);
  }
  int y = body.y + width + 4;
  line(y, 40, entry.title, pixelui::kTitle);
  y += 46;
  if (!entry.detail.empty()) {
    line(y, 36, entry.detail, pixelui::kBody);
    y += 40;
  }
  if (!entry.note.empty()) line(y, 30, entry.note, pixelui::kSmall);

  const int half = (body.width - 12) / 2, top = body.bottom() - 52;
  const auto button = [&](int x, const char* label, fui::ActionId action) {
    fui::ButtonProps props;
    props.label = label;
    props.action = action;
    props.inputMask = fui::InputTouch;
    props.text.font = pixelui::kSmall;
    props.text.align = fui::TextAlign::Center;
    props.styles = pixelui::buttonStyles();
    screen.button(props, fui::makeRect(x, top, half, 48));
  };
  if (shown > 0) button(body.x, "Move to top", ACTION_TOP);
  button(body.x + half + 12, "Remove", ACTION_REMOVE);
}

void QrCodesActivity::buildScreen(UiScreen& screen) {
  pixelui::FontScope fonts(uiTarget, renderer, true);
  char title[32] = "QR Codes";
  if (view == View::Banks) std::snprintf(title, sizeof(title), "Choose a bank");
  if (view == View::Code) std::snprintf(title, sizeof(title), "%d of %d", shown + 1, static_cast<int>(entries.size()));
  pluginui::header(screen, title, toybox::headerStatus(renderer));
  if (view == View::Code) return buildCode(screen);
  if (listItems.empty()) {
    const int count = listCount();
    listItems.reserve(count);
    subtitles.assign(count, "");
    for (int n = 0; n < count; ++n) {
      fui::ListItem item;
      if (view == View::Banks) {
        item.label = qrcodes::kBanks[n].name;
      } else if (n < static_cast<int>(entries.size())) {
        const auto& entry = entries[n];
        item.label = entry.title.c_str();
        subtitles[n] = entry.note.empty() ? entry.detail : entry.detail + "  " + entry.note;
      } else if (n == static_cast<int>(entries.size())) {
        item.label = "Add a bank account";
        subtitles[n] = message.empty() ? "Or write them in /qr.txt" : message;
        item.value = "+";
      } else {
        item.label = "Add a Wi-Fi network";
        subtitles[n] = "Guests scan it to join";
        item.value = "+";
      }
      if (!subtitles[n].empty()) item.subtitle = subtitles[n].c_str();
      item.actionValue = static_cast<int16_t>(n);
      listItems.push_back(item);
    }
  }
  fui::ListProps props;
  pluginui::styleRows(props, false);
  if (view == View::Banks) props.rowHeight = 60;
  props.items = listItems.data();
  props.count = static_cast<uint16_t>(listItems.size());
  props.action = ACTION_ROW;
  props.inputMask = static_cast<uint16_t>(fui::InputTouch);
  props.valueInset = 8;
  syncListViewport(screen, props);
  pluginui::list(screen, props);
}

void QrCodesActivity::drawFooter() {
  const bool list = view != View::Code;
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), list ? tr(STR_SELECT) : "", tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}
