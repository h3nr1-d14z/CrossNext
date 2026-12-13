#pragma once

// Sudoku on screen. Freestanding builders over plain models: these know
// FreeInkUI and Toybox tokens and nothing else, so host-tests/ui can build every
// screen against a fake draw target and ask what it drew and what it made
// tappable.

#include "../ui/ToyboxScreen.h"
#include <string>

#include "SudokuFlow.h"
#include "SudokuGame.h"
#include "SudokuPrefs.h"
#include "SudokuSteps.h"

namespace sudokuui {

namespace fui = freeink::ui;

enum : fui::ActionId {
  ActionMenuRow = 1,
  // The headline: the largest thing on the front door is also the commonest tap.
  ActionPlay = 2,
  ActionHowToNext = 3,
  ActionUndo = 4,
  ActionHint = 5,
  // The status capsule. Inert while solving; the door to the stats once the
  // grid is finished.
  ActionSeeResult = 6,
  ActionAgain = 7,
  ActionDone = 8,
  // A level chosen straight off the front door's ladder, value = the Level.
  ActionPickLevel = 9,
  ActionHowToPrevious = 10,
  ActionApplySettings = 11,
  ActionMenu = 12,
  ActionNotes = 13,
  ActionNew = 15,
  ActionToggleMatches = 16,
  // A number key, value 0 for Erase.
  ActionDigit = 17,
  ActionToggleOrder = 18,
  ActionAutoNotes = 19,
  // A settings switch, value = which (SettingRow).
  ActionToggleSetting = 20,
  // The explained hint's buttons.
  ActionHintApply = 21,
  ActionHintLearn = 22,
  ActionHintClose = 23,
  // The strategy guide: a row of the list (value = strategy index), its pages,
  // and practising on the lesson's puzzle.
  ActionOpenStrategy = 24,
  ActionStrategyPage = 25,  // value = page to show
  ActionPractice = 26,
};

enum class SettingRow : int { Matches = 0, NumberFirst, ExplainHints, Mistakes, ShadeUnits, Timer, Count };

enum class MenuRow : int { Settings = 0, HowTo, Strategies, Count };

struct MenuModel {
  sudoku::Level level = sudoku::Level::Easy;
  // A puzzle left half solved, drawn as the ornament and resumed by the
  // headline. Without one the headline starts a fresh puzzle instead.
  bool hasGame = false;
  sudoku::Game game{};
  sudoku::Record record{};
  int selected = -1;
};

struct SettingsModel {
  sudoku::Level level = sudoku::Level::Easy;
  sudoku::Prefs prefs{};
  bool saveFailed = false;
};

// The guide's list, a page of it at a time.
struct StrategiesModel {
  int page = 0;
};
int strategyListPages();

// One lesson: page 0 is the text, page 1 the lesson's example on a board.
struct StrategyModel {
  int index = 0;
  int page = 0;
  bool hasExample = false;
  sudoku::Grid before{};
  sudoku::Step step{};
  std::string explanation;
};

struct HowToModel {
  int page = 0;
};

struct BoardModel {
  sudoku::Game game{};
  // True while a puzzle is being carved. The grid is empty then, and the
  // capsule says so rather than the app looking frozen.
  bool generating = false;
  int selectedCell = sudoku::kNoCell;
  bool notesMode = false;
  // The number outlined all over the grid, 0 for none.
  int highlight = 0;
  // The key that stays pressed when numbers are chosen before cells, else -1.
  int heldKey = -1;
  // Takes the status line's place until the next tap.
  const char* notice = nullptr;
  bool showTimer = true;
  // Wrong numbers struck out as soon as they are written.
  bool markMistakes = false;
  // The selected cell's row, column and box shaded.
  bool shadeUnits = false;
  // An explained hint on the board: the proof lit up, and a panel in place of
  // the number keys saying what it is. Null for none.
  const sudoku::Step* step = nullptr;
  const char* stepText = nullptr;
  // The candidates the hint reasoned from, shown in place of the notes.
  const sudoku::Grid* stepGrid = nullptr;
};

struct ResultModel {
  // The grid you just finished, drawn as the ornament: clues as full squares
  // and your own digits as small ones, so the picture is how much of it was
  // yours. Different every time, and identical on nobody else's device.
  sudoku::Game game{};
  sudoku::Level level = sudoku::Level::Easy;
  sudoku::Technique hardest = sudoku::Technique::None;
  uint32_t elapsedMs = 0;
  uint32_t bestMs = 0;
  bool newBest = false;
  int hintsUsed = 0;
  int clues = 0;
  int solvedAtThisLevel = 0;
  int solvedTotal = 0;
};

// Grid and number-key geometry is shared by drawing and arithmetic hit tests.
// Neither regular grid consumes entries from the discrete-control table.
fui::Rect cellRect(const fui::DeviceContext& device, int cell);
bool cellAt(const fui::DeviceContext& device, int x, int y, int& cell);
// Digit 0 is Erase.
fui::Rect padKeyRect(const fui::DeviceContext& device, int digit);
bool padKeyAt(const fui::DeviceContext& device, int x, int y, int& digit);

void buildMenu(toybox::Screen& screen, const MenuModel& model);
void buildConfirmNew(toybox::Screen& screen);
void buildSettings(toybox::Screen& screen, const SettingsModel& model);
void buildHowTo(toybox::Screen& screen, const HowToModel& model);
void buildBoard(toybox::Screen& screen, const BoardModel& model);
void buildResult(toybox::Screen& screen, const ResultModel& model);
void buildStrategies(toybox::Screen& screen, const StrategiesModel& model);
void buildStrategy(toybox::Screen& screen, const StrategyModel& model);

int howToPages();

// "12:04", or "1:02:03" past the hour. Shared so the result screen and the
// front door's record line cannot format the same number two ways.
void formatClock(uint32_t ms, char* out, int size);

}  // namespace sudokuui
