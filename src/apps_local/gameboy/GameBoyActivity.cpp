#include "GameBoyActivity.h"

#include <FsHelpers.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstring>

#include "../Shelf.h"
#include "../ui/CardPanels.h"
#include "../ui/GamePanel.h"
#include "../ui/PixelMenuTheme.h"
#include "../ui/Toybox.h"
#include "GameBoyScreen.h"
#include "components/SideButtonNavigation.h"

namespace {
namespace fui = freeink::ui;
constexpr char kDir[] = "/GameBoy";
constexpr int kPerPage = 6;
constexpr size_t kPixels = GBC_WIDTH * GBC_HEIGHT;
constexpr uint32_t kFrameMicros = 16743;
// A tap shorter than a game's own polling would be lost.
constexpr int kTapFrames = 5;
// Quick paints are faint and leave ghosts. One ordinary paint cleans them up
// when the picture rests, or after this many if it never does.
constexpr uint32_t kRestMs = 700, kMaxQuick = 150;

enum : fui::ActionId { ActionGame = 1, ActionButton = 2 };
enum Button : int { Continue, Restart, Others, NextPage };

struct StateHead {
  char magic[4];
  uint32_t machineSize, ramSize;
  uint8_t cartridge[0x1C];  // the header from 0x134: title to checksums
};

StateHead headFor(const GbCart& cart) {
  StateHead h{{'X', 'G', 'B', '1'}, uint32_t(gbc_size()), uint32_t(cart.ramSize), {}};
  std::memcpy(h.cartridge, cart.rom + 0x134, sizeof(h.cartridge));
  return h;
}

std::string path(const std::string& game, const char* extension) { return std::string(kDir) + "/" + game + extension; }

bool isGame(const std::string& name) {
  return name[0] != '.' && (FsHelpers::checkFileExtension(name, ".gb") || FsHelpers::checkFileExtension(name, ".gbc"));
}

bool readAll(HalFile& file, uint8_t* out, size_t size) {
  while (size) {
    const int got = file.read(out, std::min<size_t>(size, 32768));
    if (got <= 0) return false;
    out += got;
    size -= got;
  }
  return true;
}
}  // namespace

std::unique_ptr<Activity> GameBoyActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<GameBoyActivity>(renderer, mappedInput);
}

void GameBoyActivity::onEnter() {
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  toybox::ensureFonts(renderer);
  Storage.ensureDirectoryExists(kDir);
  auto dir = Storage.open(kDir);
  char name[256];
  if (dir && dir.isDirectory())
    for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) {
      if (file.isDirectory()) continue;
      file.getName(name, sizeof(name));
      if (isGame(name)) games.emplace_back(name);
    }
  std::sort(games.begin(), games.end(), FsHelpers::naturalLess);
  requestUpdate();
}

void GameBoyActivity::onExit() { close(); }

void GameBoyActivity::prepareForChild() {
  stop();
  held = tapped = 0;
  pictureOnly = false;
  stale = true;
  slot = Slot::Empty;
}

void GameBoyActivity::prepareForSleep() {
  stop();
  save();
}

// ---- The cartridge

bool GameBoyActivity::open(const std::string& name) {
  close();
  HalFile file;
  if (!Storage.openFileForRead("GAMEBOY", std::string(kDir) + "/" + name, file)) return false;
  const size_t size = file.size();
  size_t ramSize = 0;
  rom = HalMemory::allocatePsram(size);
  pictures = HalMemory::allocatePsram(kPixels * 2);
  if (!rom || !pictures || !readAll(file, rom.get(), size)) return false;
  if (!gbc_check(rom.get(), size, &ramSize)) return false;
  if (ramSize) {
    ram = HalMemory::allocatePsram(ramSize);
    if (!ram) return false;
    std::memset(ram.get(), 0xFF, ramSize);
  }
  // The machine's own memory is touched on every instruction, so it goes in fast RAM if it fits.
  machine.reset(static_cast<uint8_t*>(heap_caps_malloc(gbc_size(), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
  if (!machine) machine.reset(static_cast<uint8_t*>(malloc(gbc_size())));
  std::memset(pictures.get(), 0, kPixels * 2);
  shown = pictures.get() + kPixels;
  cart = {rom.get(), size, ram.get(), ramSize, pictures.get()};
  if (!machine || !gbc_start(machine.get(), &cart)) return false;
  game = name.substr(0, name.rfind('.'));
  if (!loadState() && ramSize) {
    HalFile battery;
    const auto saved = path(game, ".sav");
    if (Storage.exists(saved.c_str()) && Storage.openFileForRead("GAMEBOY", saved, battery))
      battery.read(ram.get(), ramSize);
  }
  return true;
}

void GameBoyActivity::close() {
  stop();
  save();
  game.clear();
  machine.reset();
  pictures.reset();
  ram.reset();
  rom.reset();
}

bool GameBoyActivity::loadState() {
  HalFile file;
  const auto saved = path(game, ".state");
  StateHead head{};
  const StateHead wanted = headFor(cart);
  if (!Storage.exists(saved.c_str()) || !Storage.openFileForRead("GAMEBOY", saved, file) ||
      file.read(&head, sizeof(head)) != sizeof(head) || std::memcmp(&head, &wanted, sizeof(head)) != 0)
    return false;
  const size_t size = gbc_size();
  auto state = HalMemory::allocatePsram(size + cart.ramSize);
  if (!state || !readAll(file, state.get(), size + cart.ramSize)) return false;
  gbc_restore(machine.get(), &cart, state.get());
  if (cart.ramSize) std::memcpy(ram.get(), state.get() + size, cart.ramSize);
  return true;
}

// Where the game stands, and the cartridge's battery memory on its own in the
// format other emulators read.
void GameBoyActivity::save() {
  if (game.empty() || crashed) return;
  const auto write = [](const std::string& target, std::initializer_list<std::pair<const void*, size_t>> parts) {
    const std::string temp = target + ".tmp";
    {
      HalFile file;
      if (!Storage.openFileForWrite("GAMEBOY", temp, file)) return false;
      for (const auto& [data, size] : parts)
        if (file.write(data, size) != size) return false;
    }
    return Storage.replaceFile(temp.c_str(), target.c_str());
  };
  const StateHead head = headFor(cart);
  bool ok = write(path(game, ".state"),
                  {{&head, sizeof(head)}, {machine.get(), gbc_size()}, {cart.ram, cart.ramSize}});
  if (cart.ramSize) ok &= write(path(game, ".sav"), {{cart.ram, cart.ramSize}});
  if (!ok) LOG_ERR("GAMEBOY", "Could not save %s", game.c_str());
}

// ---- The machine's task

void GameBoyActivity::run() {
  if (running) return;
  stopping = false;
  running = true;
  // Core 0: painting and input live on core 1, and this sleeps every frame.
  if (xTaskCreatePinnedToCore(
          [](void* self) {
            static_cast<GameBoyActivity*>(self)->machineLoop();
            vTaskDelete(nullptr);
          },
          "gameboy", 6144, this, 1, nullptr, 0) != 1) {
    LOG_ERR("GAMEBOY", "No task");
    running = false;
    crashed = true;
  }
}

void GameBoyActivity::stop() {
  stopping = true;
  while (running) delay(2);
}

void GameBoyActivity::machineLoop() {
  uint32_t due = micros();
  uint8_t keys = 0;
  int keep = 0;
  while (!stopping) {
    if (const uint8_t fresh = tapped.exchange(0)) {
      keys = fresh;
      keep = kTapFrames;
    } else if (keep > 0) {
      --keep;
    } else {
      keys = 0;
    }
    const uint32_t began = micros();
    if (!gbc_frame(machine.get(), keys | held)) {
      crashed = true;
      break;
    }
    busyMicros += micros() - began;
    ++frames;
    if (slot == Slot::Empty && std::memcmp(cart.pixels, shown, kPixels) != 0) {
      std::memcpy(shown, cart.pixels, kPixels);
      slot = Slot::Full;
    }
    due += kFrameMicros;
    const int32_t left = int32_t(due - micros());
    if (left < -100000) due = micros();  // too slow to catch up: run late instead
    delay(left > 2000 ? left / 1000 : 1);
  }
  running = false;
}

// ---- Screens

void GameBoyActivity::play() {
  setEdgeBackEnabled(false);
  held = tapped = 0;
  frames = busyMicros = paints = paintMillis = 0;
  std::memcpy(shown, cart.pixels, kPixels);
  slot = Slot::Empty;
  pictureOnly = false;
  stale = true;
  message = nullptr;
  view = View::Play;
  requestUpdate();
}

void GameBoyActivity::pause() {
  stop();
  RenderLock lock(*this);
  save();
  if (crashed) message = "The game crashed. Start it over.";
  setEdgeBackEnabled(true);
  askRestart = false;
  view = View::Paused;
  requestUpdate();
}

void GameBoyActivity::press(const int button) {
  RenderLock lock(*this);
  if (button == Restart && !askRestart && !crashed) {
    askRestart = true;
    requestUpdate();
    return;
  }
  askRestart = false;
  switch (button) {
    case Continue:
      if (!crashed) play();
      return;
    case Restart:
      crashed = !gbc_start(machine.get(), &cart);
      if (!crashed) play();
      return;
    case Others:
      close();
      crashed = false;
      message = nullptr;
      view = View::List;
      break;
    case NextPage:
      page = (page + 1) * kPerPage < int(games.size()) ? page + 1 : 0;
      break;
    default:
      return;
  }
  requestUpdate();
}

void GameBoyActivity::loop() {
  if (view == View::Play) {
    run();  // also after a panel that opened over the game
    if (crashed || mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      pause();
      return;
    }
    int x = 0, y = 0;
    if (mappedInput.wasScreenTouchPressed(x, y)) {
      if (gameboy::kMenu.has(x, y, 6)) {
        mappedInput.swallowCurrentTouch();
        pause();
        return;
      }
      tapped = gameboy::buttonAt(x, y);
    }
    uint8_t keys = mappedInput.isScreenTouchHeld(x, y) ? gameboy::buttonAt(x, y) : 0;
    if (mappedInput.isPressed(MappedInputManager::Button::PageForward)) keys |= GBC_A;
    if (mappedInput.isPressed(MappedInputManager::Button::PageBack)) keys |= GBC_B;
    held = keys;

    const bool resting = ghosts && slot == Slot::Empty && millis() - paintedAt > kRestMs;
    if (!stale && (slot == Slot::Full || resting)) {
      settle = resting || quickPaints >= kMaxQuick;
      slot = Slot::Painting;
      pictureOnly = true;
      requestUpdate();
    }
    delay(6);
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (view == View::Paused)
      press(Others);
    else
      shelf::leave(renderer, mappedInput);
    return;
  }
  int x = 0, y = 0;
  if (!ready || !sidebuttons::poll(interactions, mappedInput, x, y, true)) return;
  fui::InputSnapshot input;
  input.touchReleased = true;
  input.touchX = x;
  input.touchY = y;
  const auto event = sidebuttons::route(interactions, input, mappedInput, *this, true);
  if (event.action == ActionButton) press(event.value);
  if (event.action != ActionGame || event.value < 0 || event.value >= int(games.size())) return;
  RenderLock lock(*this);
  crashed = false;
  if (open(games[event.value])) {
    play();
    return;
  }
  game.clear();
  close();
  message = "This file cannot be played here.";
  requestUpdate();
}

void GameBoyActivity::buildList(toybox::Screen& s) {
  const auto b = cardpanel::begin(s, "Game Boy");
  if (games.empty()) {
    guideui::text(s, fui::makeRect(b.x, b.y + 40, b.width, 220),
                  "Put Game Boy files (.gb) in the GameBoy folder on the card, then open this again.", 1);
    return;
  }
  const int last = std::min<int>(games.size(), (page + 1) * kPerPage);
  int y = b.y;
  for (int n = page * kPerPage; n < last; ++n, y += 92)
    gamepanel::row(s, fui::makeRect(b.x, y, b.width, 82), games[n].substr(0, games[n].rfind('.')).c_str(), ActionGame,
                   n, gamepanel::Mark::Play, false);
  if (message) pixelui::text(s.target(), fui::makeRect(b.x, y, b.width, 40), message, 4, fui::Color::Black, fui::TextAlign::Center);
  if (int(games.size()) > kPerPage)
    dashboard::button(s, fui::makeRect(b.x, b.bottom() - 60, b.width, 60), "More games", ActionButton, NextPage, false,
                      nullptr, 1);
}

void GameBoyActivity::buildPaused(toybox::Screen& s) {
  const auto b = cardpanel::begin(s, "Game Boy");
  const auto line = [&](const int y, const char* text, const int font) {
    pixelui::text(s.target(), fui::makeRect(b.x, b.y + y, b.width, 40), text, font, fui::Color::Black,
                  fui::TextAlign::Center);
  };
  line(16, game.c_str(), 1);
  line(64, message ? message : "Your place is saved.", 4);
  int y = b.y + 130;
  if (!crashed) {
    gamepanel::row(s, fui::makeRect(b.x, y, b.width, 84), "Continue", ActionButton, Continue, gamepanel::Mark::Play, true);
    y += 96;
  }
  gamepanel::row(s, fui::makeRect(b.x, y, b.width, 84), askRestart ? "Tap again to start over" : "Start over",
                 ActionButton, Restart, gamepanel::Mark::Restart, false);
  gamepanel::row(s, fui::makeRect(b.x, y + 96, b.width, 84), "Other games", ActionButton, Others, gamepanel::Mark::Menu,
                 false);
  if (frames && paints) {
    char text[64];
    std::snprintf(text, sizeof(text), "Frame %.1f ms, picture %u ms", busyMicros / 1000.0 / frames,
                  unsigned(paintMillis / paints));
    line(b.height - 48, text, 4);
  }
}

void GameBoyActivity::drawPad(toybox::Screen& s) {
  const auto rect = [](const gameboy::Box& r) { return fui::makeRect(r.x, r.y, r.w, r.h); };
  const auto key = [&](const gameboy::Box& r, const char* label, const int font) {
    dashboard::frame(s, rect(r), 3);
    pixelui::text(s.target(), rect(r), label, font, fui::Color::Black, fui::TextAlign::Center);
  };
  key(gameboy::kMenu, "Menu", 4);
  key(gameboy::kSelect, "Select", 4);
  key(gameboy::kStart, "Start", 4);
  key(gameboy::kA, "A", 1);
  key(gameboy::kB, "B", 1);
  const int c = gameboy::kPad.w / 3, x = gameboy::kPad.x, y = gameboy::kPad.y, m = c / 2;
  const auto arrow = [&](const int col, const int row, const int dx, const int dy) {
    dashboard::frame(s, fui::makeRect(x + col * c, y + row * c, c, c), 3);
    const int cx = x + col * c + m, cy = y + row * c + m, r = 16;
    const auto point = [](const int px, const int py) { return fui::Point{int16_t(px), int16_t(py)}; };
    s.target().triangle(point(cx + dx * r, cy + dy * r), point(cx - dx * r + dy * r, cy - dy * r + dx * r),
                        point(cx - dx * r - dy * r, cy - dy * r - dx * r), dashboard::ink);
  };
  arrow(1, 0, 0, -1);
  arrow(0, 1, -1, 0);
  arrow(2, 1, 1, 0);
  arrow(1, 2, 0, 1);
}

void GameBoyActivity::render(RenderLock&&) {
  const bool playing = view == View::Play;
  const auto picture = [&] {
    gameboy::drawPicture(shown, renderer.getFrameBuffer(), renderer.getDisplayWidthBytes(), renderer.getDisplayHeight());
  };
  if (playing && pictureOnly.exchange(false)) {
    const uint32_t began = millis();
    picture();
    renderer.displayBuffer(HalDisplay::FAST_REFRESH, !settle);
    paintedAt = millis();
    ghosts = !settle;
    quickPaints = settle ? 0 : quickPaints + 1;
    if (!settle) {
      ++paints;
      paintMillis += paintedAt - began;
    }
    slot = Slot::Empty;
    return;
  }

  renderer.clearScreen();
  fui::GfxRendererTarget target = toybox::makeTarget(renderer);
  pixelui::bindFonts(target, renderer);
  const fui::InputSnapshot none{};
  ready = false;
  toybox::Frame frame(target, target.deviceContext(), none, interactions, nullptr, toybox::headerStatus(renderer));
  static const fui::ThemeTokens tokens = toybox::themeTokens();
  toybox::Screen screen(frame, tokens);
  if (playing) {
    chrome::recordPaintedHeader(0, false);
    drawPad(screen);
    picture();
  } else {
    view == View::List ? buildList(screen) : buildPaused(screen);
    ready = true;
    toybox::reportOverflow(interactions, "GameBoy", &renderer);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  ghosts = false;
  quickPaints = 0;
  paintedAt = millis();
  if (playing && slot == Slot::Painting) slot = Slot::Empty;
  stale = false;
}
