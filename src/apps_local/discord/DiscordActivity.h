#pragma once

#include <memory>
#include <string>
#include <vector>

#include "DiscordCore.h"
#include "activities/CatalogActivity.h"

// Discord through the user's relay: where the user was tagged or answered,
// anywhere in the server, with a reply in place; any channel to read and write.
class DiscordActivity final : public CatalogActivity {
 public:
  static std::unique_ptr<Activity> create(GfxRenderer&, MappedInputManager&);
  DiscordActivity(GfxRenderer& renderer, MappedInputManager& input) : CatalogActivity("Discord", renderer, input) {}
  void onEnter() override;
  void onExit() override;

 private:
  // Opens on the mentions; their first row leads to the channels.
  enum class View : uint8_t { Mentions, Mention, Channels, Channel };
  static constexpr freeink::ui::ActionId ACTION_REPLY = ACTION_USER + 2;

  View view = View::Mentions;
  discord::Config config;
  bool configured = false;
  std::vector<discord::Message> messages;
  std::string latest, status;
  std::vector<std::string> labels;
  std::vector<freeink::ui::ListItem> listItems;
  unsigned long nextPoll = 0, lastRead = 0;
  bool readOnce = false;

  std::vector<discord::Mention> mentions;  // oldest first; shown newest first
  std::string mentionsLatest, mentionStatus = "Checking";
  std::string seenId, seenAtOpen;  // newest mention the user has looked at
  discord::Sweep sweep;
  unsigned long nextMentions = 0;
  bool mentionsOnce = false;
  int shownMention = 0;  // row in the list, 0 = newest
  std::vector<std::string> subtitles, times;
  std::string channelName;  // the open channel, as the relay names it
  std::string homeName;
  std::string replyLabel;
  std::string channelId;    // the open channel; empty for home
  std::vector<discord::Channel> channels;
  // Names offered after "@" while typing, newest first; asked once per visit.
  std::vector<std::string> people;
  bool peopleAsked = false;
  bool channelsOnce = false;
  int shownChannel = 0;     // row of the open channel in the list

  void fetchMentions();
  void open(View next, int select);
  void step(int by);
  void markSeen();
  int unseen() const;
  const discord::Mention& mentionAt(int row) const { return mentions[mentions.size() - 1 - row]; }
  void buildMention(UiScreen& screen);
  static void onReplyEvent(const freeink::ui::ActionEvent&, void* user);

  int request(const char* method, const std::string& path, const std::string& body, std::string& answer);
  void poll();
  void compose(const std::string& draft = {});
  void offerPeople(class KeyboardEntryActivity& keyboard);
  void reply(const std::string& draft = {});
  void fetchChannels();
  void openChannel(const std::string& id, const std::string& name);
  void show(bool toBottom);

  void startBrowse() override;
  bool handleCustomInput() override;
  bool hasSearch() const override { return false; }
  void performSearch(const std::string&) override {}
  void downloadFinished(bool) override {}
  void wifiSelectionCancelled() override;
  int listCount() const override;
  void activateIndex(int index) override;
  void onBackButton() override;
  void buildScreen(UiScreen& screen) override;
  void drawFooter() override;
};
