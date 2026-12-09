#pragma once

#include <memory>
#include <string>
#include <vector>

#include "QrCore.h"
#include "activities/UiListActivity.h"

// Bank accounts and other codes from /qr.txt, shown full screen to be scanned.
class QrCodesActivity final : public UiListActivity {
 public:
  static std::unique_ptr<Activity> create(GfxRenderer&, MappedInputManager&);
  QrCodesActivity(GfxRenderer& renderer, MappedInputManager& input) : UiListActivity("QrCodes", renderer, input) {}
  void onEnter() override;

 private:
  enum class View : uint8_t { List, Banks, Code };
  static constexpr freeink::ui::ActionId ACTION_TOP = ACTION_USER;
  static constexpr freeink::ui::ActionId ACTION_REMOVE = ACTION_USER + 1;

  View view = View::List;
  std::vector<std::string> lines;  // the file as it is
  std::vector<qrcodes::Entry> entries;
  std::vector<std::string> subtitles;
  std::vector<freeink::ui::ListItem> listItems;
  std::string message;
  bool readable = true;
  int shown = 0;

  void load();
  bool save(const std::vector<std::string>& content);
  void open(View next, int index = 0, const char* note = nullptr);
  void step(int by);
  void askAccount(int bank, const std::string& typed = {}, const char* title = nullptr);
  void askNote(int bank, const std::string& account);
  void askWifiName(const std::string& typed = {}, const char* title = nullptr);
  void askWifiPassword(const std::string& name, const std::string& typed = {}, const char* title = nullptr);
  void append(const std::string& line);
  void toTop();
  void remove();
  void buildCode(UiScreen& screen);

  bool handleCustomInput() override;
  int listCount() const override;
  void activateIndex(int index) override;
  void onBackButton() override;
  void buildScreen(UiScreen& screen) override;
  void drawFooter() override;
};
