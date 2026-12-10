#include "KakuroActivity.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../../../lib/GfxRenderer/PaintClock.h"
#include "../Shelf.h"
#include "../sudoku/SudokuDigits.h"
#include "KakuroDigits.h"
#include "../ui/Dashboard.h"
#include "../ui/FitText.h"
#include "../ui/GamePanel.h"
#include "../ui/LightUi.h"
#include "../ui/PixelMenuTheme.h"
#include "../ui/Toybox.h"
#include "../ui/ToyboxFonts.h"
#include "../ui/ToyboxTheme.h"
#include "components/SideButtonNavigation.h"

namespace kk = kakuro;
namespace fui = freeink::ui;

namespace {

constexpr char kSavePath[] = "/.crosspoint/kakuro.sav";
constexpr char kSaveTemp[] = "/.crosspoint/kakuro.tmp";
constexpr auto black = dashboard::ink;

enum : fui::ActionId {
  ActionPlay = 1,
  ActionNew,
  ActionLevel,
  ActionHowTo,
  ActionDigit,
  ActionNotes,
  ActionUndo,
  ActionHint,
  ActionResult,
  ActionMenu,
};

const char* levelName(const kk::Level level) {
  switch (level) {
    case kk::Level::Easy:
      return "Easy";
    case kk::Level::Medium:
      return "Medium";
    case kk::Level::Hard:
      return "Hard";
  }
  return "";
}

fui::Rect rect(int x, int y, int w, int h) { return fui::makeRect(x, y, w, h); }

void formatClock(const uint32_t ms, char* out, const int size) {
  const auto seconds = ms / 1000, hours = seconds / 3600;
  if (hours)
    std::snprintf(out, size, "%u:%02u:%02u", unsigned(hours), unsigned(seconds / 60 % 60), unsigned(seconds % 60));
  else
    std::snprintf(out, size, "%02u:%02u", unsigned(seconds / 60), unsigned(seconds % 60));
}

fui::Rect begin(toybox::Screen& s, const char* clock = nullptr) {
  pixelui::Header header;
  header.title = "Kakuro";
  header.back = true;
  header.trailingLabel = clock;
  pixelui::header(s, header);
  pixelui::begin(s);
  return s.body();
}

void text(toybox::Screen& s, const fui::Rect r, const char* value, const int font = pixelui::kBody,
          const fui::TextAlign align = fui::TextAlign::Center, const fui::Color color = fui::Color::Black) {
  pixelui::text(s.target(), r, value, font, color, align);
}

// Board geometry, shared by drawing and the hit tests.
struct Layout {
  fui::Rect grid, help, pad, tools;
  int cell = 0;
};

Layout layout(const fui::DeviceContext& d, const int size) {
  const auto body = pixelui::geometry(d).body;
  const int x = body.x + 8, w = body.width - 16, bottom = body.bottom() - 6;
  Layout g;
  g.tools = rect(x, bottom - 56, w, 56);
  g.pad = rect(x, g.tools.y - 8 - 116, w, 116);
  g.help = rect(x, g.pad.y - 8 - 58, w, 58);
  const int room = g.help.y - 6 - (body.y + 4);
  g.cell = std::min(w / size, room / size);
  g.grid = rect(x + (w - g.cell * size) / 2, body.y + 4 + (room - g.cell * size) / 2, g.cell * size, g.cell * size);
  return g;
}

fui::Rect keyRect(const Layout& g, const int digit) {
  const int n = digit ? digit - 1 : 9;  // 0 is Erase, last
  const int w = (g.pad.width - 4 * 6) / 5, h = (g.pad.height - 6) / 2;
  return rect(g.pad.x + n % 5 * (w + 6), g.pad.y + n / 5 * (h + 6), w, h);
}

bool cellAt(const Layout& g, const int size, const int x, const int y, int& cell) {
  if (x < g.grid.x || x >= g.grid.right() || y < g.grid.y || y >= g.grid.bottom()) return false;
  cell = (y - g.grid.y) / g.cell * size + (x - g.grid.x) / g.cell;
  return true;
}

bool keyAt(const Layout& g, const int x, const int y, int& digit) {
  for (int n = 0; n <= 9; ++n) {
    const auto r = keyRect(g, n);
    if (x >= r.x - 3 && x < r.right() + 3 && y >= r.y - 3 && y < r.bottom() + 3) {
      digit = n;
      return true;
    }
  }
  return false;
}

// "16 in 2: 79", or every way it can still be made with what is written.
void runHelp(const kk::Game& game, const int run, const char* name, char* out, const int size) {
  const kk::Run& r = game.puzzle.runs[run];
  const kk::RunState state = kk::runState(game, run);
  kk::Mask ways[12];
  const int count = kk::combinations(r.length, r.sum, ways);
  int at = std::snprintf(out, size, "%s %d in %d:", name, r.sum, r.length);
  int shown = 0;
  for (int i = 0; i < count && at < size - 12; ++i) {
    if ((ways[i] & state.used) != state.used) continue;  // must hold what is already written
    if (shown == 5) {
      at += std::snprintf(out + at, size - at, " ...");
      break;
    }
    out[at++] = ' ';
    for (int d = 1; d <= 9; ++d)
      if (ways[i] & kk::bitFor(d)) out[at++] = static_cast<char>('0' + d);
    out[at] = 0;
    ++shown;
  }
  if (!shown) std::snprintf(out + at, size - at, " no way with these digits");
}

void drawClue(toybox::Screen& s, const fui::Rect r, const int down, const int across, const bool lit,
              const bool downWrong, const bool acrossWrong) {
  auto& t = s.target();
  // A clue for the selected cell is drawn open: white with a frame.
  if (lit) {
    t.fill(r, dashboard::paper);
    t.stroke(r, black, 2);
  } else {
    t.fill(r, black);
  }
  if (!down && !across) return;
  const auto ink = lit ? fui::Color::Black : fui::Color::White;
  t.line({int16_t(r.x + 2), int16_t(r.y + 2)}, {int16_t(r.right() - 3), int16_t(r.bottom() - 3)}, 2,
         fui::Paint::solid(ink));
  const int half = r.width / 2;
  // Digits drawn at their own size, never scaled: 13, 18 or 24 px tall.
  const numerals::Face& face = half < 26 ? kakurodigits::small : half < 34 ? kakurodigits::medium : kakurodigits::large;
  // Wide enough for two digits; as tall as the digits, so they keep to the corner.
  const int wide = half + 2, high = numerals::glyph('0', face)->height + 2;
  char value[4];
  if (across) {
    std::snprintf(value, sizeof(value), "%d", across);
    // Pushed into the top right corner, away from the diagonal.
    const auto box = rect(r.right() - 4 - wide, r.y + 4, wide, high);
    numerals::draw(t, box, value, ink, face, 1024, true);
    if (acrossWrong) t.fill(rect(box.x + 4, box.y + box.height / 2, box.width - 8, 2), fui::Paint::solid(ink));
  }
  if (down) {
    std::snprintf(value, sizeof(value), "%d", down);
    const auto box = rect(r.x + 4, r.bottom() - 4 - high, wide, high);
    numerals::draw(t, box, value, ink, face, 1024);
    if (downWrong) t.fill(rect(box.x + 4, box.y + box.height / 2, box.width - 8, 2), fui::Paint::solid(ink));
  }
}

void drawBoard(toybox::Screen& s, const Layout& g, const kk::Game& game, const int selected) {
  const auto& p = game.puzzle;
  const int size = p.size, cell = g.cell;
  auto& t = s.target();
  const bool hasSelection = kk::isWhite(game, selected);
  const int selAcross = hasSelection ? p.across[selected] : -1, selDown = hasSelection ? p.down[selected] : -1;
  for (int n = 0; n < size * size; ++n) {
    const auto r = rect(g.grid.x + n % size * cell, g.grid.y + n / size * cell, cell, cell);
    if (kk::isBlock(p, n)) {
      // Which runs start here: the cell to the right and the one below.
      const int right = n % size + 1 < size ? n + 1 : -1, below = n + size < size * size ? n + size : -1;
      const int acrossRun = p.acrossSum[n] && right >= 0 ? p.across[right] : -1;
      const int downRun = p.downSum[n] && below >= 0 ? p.down[below] : -1;
      const bool lit = (acrossRun >= 0 && acrossRun == selAcross) || (downRun >= 0 && downRun == selDown);
      drawClue(s, r, p.downSum[n], p.acrossSum[n], lit, downRun >= 0 && kk::runWrong(game, downRun),
               acrossRun >= 0 && kk::runWrong(game, acrossRun));
      continue;
    }
    const int value = game.entry[n];
    char one[2] = {0, 0};
    if (value) {
      one[0] = static_cast<char>('0' + value);
      numerals::draw(t, r.inset({5, 5, 5, 5}), one, fui::Color::Black, sudokudigits::entry, cell < 40 ? 700 : 1024);
      if (kk::cellClashes(game, n))
        t.line({int16_t(r.x + 7), int16_t(r.bottom() - 7)}, {int16_t(r.right() - 7), int16_t(r.y + 7)}, 3, black);
    } else if (game.note[n] && cell >= 36) {
      const int third = (cell - 6) / 3;
      for (int d = 1; d <= 9; ++d) {
        if (!(game.note[n] & kk::bitFor(d))) continue;
        one[0] = static_cast<char>('0' + d);
        numerals::draw(t, rect(r.x + 3 + (d - 1) % 3 * third, r.y + 3 + (d - 1) / 3 * third, third, third), one,
                       fui::Color::Black, sudokudigits::note, 1024);
      }
    }
  }
  // Lines between white cells, the frame round the whole board.
  for (int n = 0; n <= size; ++n) {
    t.fill(rect(g.grid.x + n * cell - (n == size ? 1 : 0), g.grid.y, 1, cell * size), black);
    t.fill(rect(g.grid.x, g.grid.y + n * cell - (n == size ? 1 : 0), cell * size, 1), black);
  }
  t.stroke(g.grid, black, 3);
  if (hasSelection)
    t.stroke(rect(g.grid.x + selected % size * cell - 1, g.grid.y + selected / size * cell - 1, cell + 2, cell + 2),
             black, 5);
}

void key(toybox::Screen& s, const fui::Rect r, const fui::ActionId id, const int value, const bool pressed,
         const char* label, const int font = pixelui::kTitle) {
  const bool on = s.frame().buttonSelected(id, value, pressed);
  if (on)
    lightui::surface(s.target(), r, black);
  else
    dashboard::frame(s, r);
  dashboard::hit(s, r, id, value);
  text(s, r, label, font, fui::TextAlign::Center, on ? fui::Color::White : fui::Color::Black);
}

}  // namespace

std::unique_ptr<Activity> KakuroActivity::create(GfxRenderer& renderer, MappedInputManager& mappedInput) {
  return makeUniqueNoThrow<KakuroActivity>(renderer, mappedInput);
}

void KakuroActivity::onEnter() {
  Activity::onEnter();
  toybox::ensureFonts(renderer);
  screen = Screen::Menu;
  notice = nullptr;
  lastTickMs = millis();
  rng = static_cast<uint32_t>(millis()) * 2654435761u + 1u;
  loadState();
  if (hasGame) menuLevel = game.puzzle.level;
  requestUpdate();
}

void KakuroActivity::onExit() {
  saveState();
  Activity::onExit();
}

bool KakuroActivity::handleHomeGesture() {
  generating = generateDeferred = false;
  return false;
}

uint32_t KakuroActivity::surfaceMeaning() const {
  const uint32_t a = paintclock::mixMeaning(paintclock::kMeaningSeed, static_cast<uint32_t>(screen));
  const uint32_t b = paintclock::mixMeaning(a, generating ? 1u : 0u);
  return paintclock::mixMeaning(b, game.solved ? 1u : 0u);
}

void KakuroActivity::goTo(const Screen next) {
  screen = next;
  interactionsReady = false;
  notice = nullptr;
  requestUpdate();
}

void KakuroActivity::beginGame() {
  generating = true;
  generateDeferred = true;
  resultRecorded = false;
  newBest = false;
  selected = kk::kNoCell;
  notesMode = false;
  goTo(Screen::Board);
}

void KakuroActivity::tickClock() {
  const unsigned long now = millis();
  const unsigned long since = now - lastTickMs;
  lastTickMs = now;
  if (screen != Screen::Board || generating || game.solved || !hasGame) return;
  game.elapsedMs += static_cast<uint32_t>(since);
}

void KakuroActivity::loadState() {
  hasGame = false;
  if (!Storage.exists(kSavePath)) return;
  auto buffer = makeUniqueNoThrow<uint8_t[]>(kk::kSaveBytes);
  if (!buffer) return;
  const size_t length = Storage.readFileToBuffer(kSavePath, reinterpret_cast<char*>(buffer.get()), kk::kSaveBytes);
  bool has = false;
  if (!kk::readSave(buffer.get(), static_cast<int>(length), record, game, has)) {
    LOG_ERR("KAKURO", "save not readable, starting fresh");
    return;
  }
  hasGame = has;
  resultRecorded = hasGame && game.solved;
}

void KakuroActivity::saveState() {
  auto buffer = makeUniqueNoThrow<uint8_t[]>(kk::kSaveBytes);
  if (!buffer) return;
  const int length = kk::writeSave(record, hasGame ? &game : nullptr, buffer.get());
  HalFile file;
  if (!Storage.openFileForWrite("KAKURO", kSaveTemp, file)) return;
  const bool written = file.write(buffer.get(), length) == static_cast<size_t>(length);
  file.close();
  if (!written || !Storage.replaceFile(kSaveTemp, kSavePath)) LOG_ERR("KAKURO", "could not save");
}

void KakuroActivity::finishIfSolved() {
  if (!game.solved || resultRecorded) return;
  resultRecorded = true;
  const int level = static_cast<int>(game.puzzle.level);
  const uint32_t before = record.bestMs[level];
  kk::recordSolve(record, game);
  newBest = record.bestMs[level] != before;
  saveState();
  goTo(Screen::Result);
}

void KakuroActivity::pressCell(const int cell) {
  notice = nullptr;
  if (!kk::isWhite(game, cell)) return;
  selected = cell;
  requestUpdate();
}

void KakuroActivity::pressKey(const int digit) {
  notice = nullptr;
  if (!kk::isWhite(game, selected)) {
    notice = "Tap a white cell first";
    requestUpdate();
    return;
  }
  if (notesMode && digit)
    kk::toggleNote(game, selected, digit);
  else
    kk::setDigit(game, selected, digit);
  requestUpdate();
  finishIfSolved();
}

void KakuroActivity::loop() {
  tickClock();

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (screen == Screen::Menu) {
      saveState();
      shelf::leave(renderer, mappedInput);
      return;
    }
    if (screen == Screen::Board) {
      generating = generateDeferred = false;
      saveState();
    }
    goTo(screen == Screen::Result ? Screen::Board : Screen::Menu);
    return;
  }

  // One try per pass, after the frame that says a puzzle is being made.
  if (generating) {
    if (generateDeferred) {
      generateDeferred = false;
      return;
    }
    // Tries for about a fifth of a second a pass: a hard grid takes some
    // hundreds of them, each a few milliseconds here.
    const unsigned long start = millis();
    while (millis() - start < 200) {
      if (!kk::generate(making, menuLevel, work, rng, 1)) continue;
      kk::startGame(game, making);
      hasGame = true;
      generating = false;
      lastTickMs = millis();
      saveState();
      requestUpdate();
      break;
    }
    return;
  }

  fui::InputSnapshot input;
  int tapX = 0, tapY = 0;
  if (sidebuttons::poll(interactions, mappedInput, tapX, tapY)) {
    input.touchReleased = true;
    input.touchX = static_cast<int16_t>(tapX);
    input.touchY = static_cast<int16_t>(tapY);
  }
  if (!input.touchReleased || !interactionsReady) return;

  if (screen == Screen::Board && hasGame) {
    const auto g = layout(toybox::makeTarget(renderer).deviceContext(), game.puzzle.size);
    int cell = 0, digit = 0;
    if (cellAt(g, game.puzzle.size, tapX, tapY, cell)) {
      if (surfaceRevealed()) pressCell(cell);
      return;
    }
    if (!game.solved && keyAt(g, tapX, tapY, digit)) {
      if (surfaceRevealed()) pressKey(digit);
      return;
    }
  }

  const fui::ActionEvent event = sidebuttons::route(interactions, input, mappedInput, *this);
  switch (event.action) {
    case ActionPlay:
      if (hasGame && !game.solved) {
        lastTickMs = millis();
        goTo(Screen::Board);
      } else {
        beginGame();
      }
      return;
    case ActionNew:
      beginGame();
      return;
    case ActionLevel:
      menuLevel = static_cast<kk::Level>(std::clamp<int>(event.value, 0, kk::kLevelCount - 1));
      requestUpdate();
      return;
    case ActionHowTo:
      goTo(Screen::HowTo);
      return;
    case ActionDigit:
      if (screen == Screen::Board && event.value >= 0 && event.value <= 9) pressKey(event.value);
      return;
    case ActionNotes:
      notesMode = !notesMode;
      notice = nullptr;
      requestUpdate();
      return;
    case ActionUndo: {
      const int cell = kk::undoOnce(game);
      notice = cell == kk::kNoCell ? "Nothing to undo" : nullptr;
      if (cell != kk::kNoCell) selected = cell;
      requestUpdate();
      return;
    }
    case ActionHint: {
      const int cell = kk::hint(game, selected);
      if (cell != kk::kNoCell) selected = cell;
      notice = cell == kk::kNoCell ? nullptr : "A hint: no best time for this one";
      requestUpdate();
      finishIfSolved();
      return;
    }
    case ActionResult:
      goTo(Screen::Result);
      return;
    case ActionMenu:
      saveState();
      goTo(Screen::Menu);
      return;
    default:
      return;
  }
}

void KakuroActivity::render(RenderLock&&) {
  renderer.clearScreen();
  fui::GfxRendererTarget target = toybox::makeTarget(renderer);
  pixelui::bindFonts(target, renderer);
  const fui::DeviceContext device = target.deviceContext();
  const fui::InputSnapshot noInput{};
  interactionsReady = false;
  toybox::Frame frame(target, device, noInput, interactions, nullptr, toybox::headerStatus(renderer));
  toybox::Screen s(frame);
  char line[96];

  switch (screen) {
    case Screen::Menu: {
      const auto a = begin(s);
      int y = a.y + 8;
      // Records for the chosen level.
      const int level = static_cast<int>(menuLevel);
      char best[16] = "--";
      if (record.bestMs[level]) formatClock(record.bestMs[level], best, sizeof(best));
      std::snprintf(line, sizeof(line), "Solved %d  ·  best %s on %s", record.solved[level], best, levelName(menuLevel));
      text(s, rect(a.x, y, a.width, 32), line, pixelui::kSmall);
      y += 44;
      // How big each level is, on the level buttons.
      text(s, rect(a.x, y, a.width, 30), "Level", pixelui::kBody, fui::TextAlign::Left);
      y += 34;
      const int gap = 8, w = (a.width - 2 * gap) / 3;
      for (int n = 0; n < kk::kLevelCount; ++n) {
        const auto r = rect(a.x + n * (w + gap), y, w, 76);
        const bool on = n == level;
        if (on)
          lightui::surface(s.target(), r, black);
        else
          dashboard::frame(s, r);
        dashboard::hit(s, r, ActionLevel, n);
        const auto ink = on ? fui::Color::White : fui::Color::Black;
        text(s, rect(r.x, r.y + 8, r.width, 32), levelName(static_cast<kk::Level>(n)), pixelui::kBody,
             fui::TextAlign::Center, ink);
        const int size = kk::sizeFor(static_cast<kk::Level>(n));
        std::snprintf(line, sizeof(line), "%dx%d", size, size);
        text(s, rect(r.x, r.y + 42, r.width, 26), line, pixelui::kSmall, fui::TextAlign::Center, ink);
      }
      y += 96;
      const bool resume = hasGame && !game.solved;
      const int h = 64;
      if (resume) {
        char clock[16];
        formatClock(game.elapsedMs, clock, sizeof(clock));
        std::snprintf(line, sizeof(line), "Continue  (%s, %s)", levelName(game.puzzle.level), clock);
        gamepanel::row(s, rect(a.x, y, a.width, h), line, ActionPlay, 0, gamepanel::Mark::Play, true);
        y += h + 10;
      }
      gamepanel::row(s, rect(a.x, y, a.width, h), resume ? "New puzzle" : "Play", resume ? ActionNew : ActionPlay, 0,
                     resume ? gamepanel::Mark::Restart : gamepanel::Mark::Play, !resume);
      y += h + 10;
      gamepanel::row(s, rect(a.x, y, a.width, h), "How to play", ActionHowTo, 0, gamepanel::Mark::Help);
      break;
    }
    case Screen::HowTo: {
      const auto a = begin(s);
      const char* rules =
          "Fill the white cells with digits 1 to 9.\n\n"
          "A number on a dark cell is a sum: the one above the line for the cells to its right, the one "
          "below the line for the cells beneath it.\n\n"
          "The digits of one run add up to its sum, and no digit is used twice in a run.\n\n"
          "Tap a cell, then a number. Notes keeps small pencil marks. Under the board, every way each "
          "sum of the chosen cell can still be made.\n\n"
          "A digit that repeats is crossed out; a sum that can no longer be right is struck through.";
      fittext::draw(s.target(), rect(a.x + 8, a.y + 8, a.width - 16, a.height - 16), rules, pixelui::kBody, 24,
                    fui::TextAlign::Left);
      break;
    }
    case Screen::Board: {
      char clock[16];
      formatClock(game.elapsedMs, clock, sizeof(clock));
      const auto a = begin(s, generating ? nullptr : clock);
      if (generating || !hasGame) {
        std::snprintf(line, sizeof(line), "Making a %s puzzle...", levelName(menuLevel));
        text(s, rect(a.x, a.y + a.height / 2 - 40, a.width, 40), line, pixelui::kBody);
        text(s, rect(a.x, a.y + a.height / 2 + 4, a.width, 32), "one with a single answer", pixelui::kSmall);
        gamepanel::row(s, rect(a.x, a.bottom() - 70, a.width, 60), "Cancel", ActionMenu, 0, gamepanel::Mark::Back);
        break;
      }
      const auto g = layout(device, game.puzzle.size);
      drawBoard(s, g, game, selected);
      // The helper: every way the selected cell's sums can still be made.
      if (notice) {
        text(s, g.help, notice, pixelui::kSmall);
      } else if (kk::isWhite(game, selected)) {
        runHelp(game, game.puzzle.across[selected], "Across", line, sizeof(line));
        text(s, rect(g.help.x, g.help.y, g.help.width, 28), line, pixelui::kSmall, fui::TextAlign::Left);
        runHelp(game, game.puzzle.down[selected], "Down", line, sizeof(line));
        text(s, rect(g.help.x, g.help.y + 29, g.help.width, 28), line, pixelui::kSmall, fui::TextAlign::Left);
      } else {
        std::snprintf(line, sizeof(line), "%s  ·  %d cells left", levelName(game.puzzle.level), kk::emptyCount(game));
        text(s, g.help, line, pixelui::kSmall);
      }
      if (game.solved) {
        gamepanel::row(s, g.tools, "See result", ActionResult, 0, gamepanel::Mark::Menu, true);
        break;
      }
      for (int n = 0; n <= 9; ++n) {
        const auto r = keyRect(g, n);
        char label[2] = {static_cast<char>('0' + n), 0};
        key(s, r, ActionDigit, n, false, n ? label : "Erase", n ? pixelui::kTitle : pixelui::kSmall);
      }
      const char* labels[] = {notesMode ? "Notes on" : "Notes", "Undo", "Hint"};
      const fui::ActionId actions[] = {ActionNotes, ActionUndo, ActionHint};
      const int gap = 6, w = (g.tools.width - 2 * gap) / 3;
      for (int n = 0; n < 3; ++n)
        key(s, rect(g.tools.x + n * (w + gap), g.tools.y, w, g.tools.height), actions[n], 0, n == 0 && notesMode,
            labels[n], pixelui::kBody);
      break;
    }
    case Screen::Result: {
      const auto a = begin(s);
      int y = a.y + 24;
      text(s, rect(a.x, y, a.width, 48), newBest ? "Solved, a new best!" : "Solved!", pixelui::kTitle);
      y += 64;
      char clock[16];
      formatClock(game.elapsedMs, clock, sizeof(clock));
      std::snprintf(line, sizeof(line), "%s in %s", levelName(game.puzzle.level), clock);
      text(s, rect(a.x, y, a.width, 36), line, pixelui::kBody);
      y += 44;
      line[0] = 0;
      if (game.hintsUsed)
        std::snprintf(line, sizeof(line), "%d hint%s, so no best time", game.hintsUsed, game.hintsUsed == 1 ? "" : "s");
      else if (record.bestMs[static_cast<int>(game.puzzle.level)]) {
        char best[16];
        formatClock(record.bestMs[static_cast<int>(game.puzzle.level)], best, sizeof(best));
        std::snprintf(line, sizeof(line), "Best %s", best);
      }
      text(s, rect(a.x, y, a.width, 32), line, pixelui::kSmall);
      y += 40;
      std::snprintf(line, sizeof(line), "Solved %d in all", kk::totalSolved(record));
      text(s, rect(a.x, y, a.width, 32), line, pixelui::kSmall);
      gamepanel::row(s, rect(a.x, a.bottom() - 144, a.width, 64), "New puzzle", ActionNew, 0, gamepanel::Mark::Restart,
                     true);
      gamepanel::row(s, rect(a.x, a.bottom() - 70, a.width, 64), "Menu", ActionMenu, 0, gamepanel::Mark::Menu);
      break;
    }
  }

  interactionsReady = true;
  if (screen == Screen::Board)
    interactions.limitButtonActions({ActionDigit, ActionNotes, ActionUndo, ActionHint, ActionResult, ActionMenu});
  toybox::reportOverflow(interactions, "Kakuro", &renderer);
  const auto labels = mappedInput.mapLabels(tr(STR_QUEST_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
