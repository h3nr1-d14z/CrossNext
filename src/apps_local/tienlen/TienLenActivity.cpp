#include "TienLenActivity.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "../Shelf.h"
#include "../ui/PixelMenuTheme.h"
#include "../ui/Toybox.h"
#include "../ui/ToyboxSeed.h"
#include "components/SideButtonNavigation.h"

namespace {
namespace fui = freeink::ui;
namespace ui = tienlenui;
constexpr char kSavePath[] = "/.crosspoint/tienlen.sav";
constexpr uint8_t kSaveVersion = 1;
// Long enough to see each play land before the next one.
constexpr uint32_t kPaceMs = 900;
constexpr uint32_t kThinkMs = 500;
uint32_t thinkingSince = 0;

tienlen::Cards think(const tienlen::Game& game) {
  thinkingSince = millis();
  return tienlen::ponder(game, toybox::seed(), 60, [] { return millis() - thinkingSince < kThinkMs; });
}
}  // namespace

std::unique_ptr<Activity> TienLenActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<TienLenActivity>(renderer, mappedInput);
}

void TienLenActivity::onEnter() {
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  toybox::ensureFonts(renderer);
  playing = load();
  requestUpdate();
}

void TienLenActivity::onExit() { save(); }

void TienLenActivity::startHand() {
  picked = 0;
  movedAt = millis();
  view = game.over ? View::Result : View::Board;  // a white win ends it at the deal
  flash = true;
  save();
}

void TienLenActivity::afterPlay() {
  movedAt = millis();
  if (game.over) {
    picked = 0;
    view = View::Result;
    flash = true;
    save();
  }
  requestUpdate();
}

void TienLenActivity::opponents() {
  if (view != View::Board || game.over || game.turn == 0 || millis() - movedAt < kPaceMs) return;
  // Passes are not worth a pause each: run through them to the next play.
  while (!game.over && game.turn != 0) {
    const tienlen::Cards move = expert ? think(game) : tienlen::decide(game);
    RenderLock lock(*this);
    if (move ? tienlen::play(game, move) : tienlen::pass(game)) {
      if (move || !game.table) break;
      continue;
    }
    LOG_ERR("TIENLEN", "Seat %d has no move", game.turn);
    view = View::Menu;
    break;
  }
  afterPlay();
}

void TienLenActivity::press(const int button) {
  RenderLock lock(*this);
  if (button != ui::Reset) askReset = false;
  hintPass = false;
  switch (button) {
    case ui::Resume:
      if (!playing) {
        tienlen::newSession(game, toybox::seed());
        playing = true;
        startHand();
      } else if (game.over) {
        tienlen::deal(game, toybox::seed());
        startHand();
      } else {
        movedAt = millis();
        view = View::Board;
      }
      break;
    case ui::Reset:
      if (askReset) {
        tienlen::newSession(game, toybox::seed());
        startHand();
      }
      askReset = !askReset;
      break;
    case ui::Level:
      expert = !expert;
      break;
    case ui::Rules:
      view = View::Rules;
      break;
    case ui::NextHand:
      tienlen::deal(game, toybox::seed());
      startHand();
      break;
    case ui::ToMenu:
      view = View::Menu;
      break;
    case ui::Hint:
      if (game.turn != 0) return;
      picked = think(game);
      hintPass = !picked;
      break;
    case ui::Pass:
      if (game.turn == 0 && tienlen::pass(game)) {
        picked = 0;
        afterPlay();
      }
      break;
    case ui::Play:
      if (game.turn == 0 && tienlen::play(game, picked)) {
        picked = 0;
        afterPlay();
      }
      break;
    default:
      return;
  }
  requestUpdate();
}

void TienLenActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (view == View::Menu) {
      shelf::leave(renderer, mappedInput);
      return;
    }
    save();
    askReset = false;
    view = View::Menu;
    requestUpdate();
    return;
  }
  int x = 0, y = 0;
  if (ready && sidebuttons::poll(interactions, mappedInput, x, y, view != View::Board)) {
    fui::InputSnapshot input;
    input.touchReleased = true;
    input.touchX = x;
    input.touchY = y;
    const auto event = sidebuttons::route(interactions, input, mappedInput, *this, view != View::Board);
    if (event.action == ui::ActionButton) {
      press(event.value);
      return;
    }
    if (event.action == ui::ActionCard && view == View::Board) {
      hintPass = false;
      picked ^= tienlen::cardBit(event.value) & game.hand[0];
      requestUpdate();
      return;
    }
  }
  opponents();
}

void TienLenActivity::render(RenderLock&&) {
  renderer.clearScreen();
  fui::GfxRendererTarget target = toybox::makeTarget(renderer);
  pixelui::bindFonts(target, renderer);
  const fui::InputSnapshot none{};
  ready = false;
  toybox::Frame frame(target, target.deviceContext(), none, interactions, nullptr, toybox::headerStatus(renderer));
  static const fui::ThemeTokens tokens = toybox::themeTokens();
  toybox::Screen screen(frame, tokens);
  switch (view) {
    case View::Menu:
      ui::buildMenu(screen, game, playing, expert, askReset);
      break;
    case View::Board:
      ui::buildBoard(screen, {&game, picked, int(game.pot), hintPass});
      break;
    case View::Result:
      ui::buildResult(screen, game);
      break;
    case View::Rules:
      ui::buildRules(screen);
      break;
  }
  ready = true;
  toybox::reportOverflow(interactions, "TienLen", &renderer);
  const auto labels = mappedInput.mapLabels(tr(STR_QUEST_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(flash ? HalDisplay::FULL_REFRESH : HalDisplay::FAST_REFRESH);
  flash = false;
}

void TienLenActivity::save() const {
  HalFile file;
  if (!Storage.openFileForWrite("TIENLEN", kSavePath, file)) return;
  const uint8_t head[] = {kSaveVersion, uint8_t(expert), uint8_t(playing)};
  if (file.write(head, sizeof(head)) != sizeof(head) ||
      file.write(reinterpret_cast<const uint8_t*>(&game), sizeof(game)) != sizeof(game))
    LOG_ERR("TIENLEN", "Could not save the game");
}

bool TienLenActivity::load() {
  HalFile file;
  uint8_t head[3];
  if (!Storage.exists(kSavePath) || !Storage.openFileForRead("TIENLEN", kSavePath, file) ||
      file.read(head, sizeof(head)) != sizeof(head) || head[0] != kSaveVersion)
    return false;
  expert = head[1] != 0;
  if (!head[2]) return false;
  if (file.read(reinterpret_cast<uint8_t*>(&game), sizeof(game)) == sizeof(game) && tienlen::valid(game)) return true;
  game = {};
  return false;
}
