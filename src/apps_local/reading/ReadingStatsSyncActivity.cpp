#include "ReadingStatsSyncActivity.h"

#include <I18n.h>
#include <KOReaderCredentialStore.h>
#include <Memory.h>
#include <TrustedTime.h>
#include <WiFi.h>

#include "../ui/PixelMenuTheme.h"
#include "DevMode.h"
#include "ReadingStatsStore.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/settings/KOReaderSettingsActivity.h"
#include "components/UITheme.h"
#include "network/WifiPowerSaveGuard.h"

using readingstats::cloud::Result;
namespace fui = freeink::ui;
void ReadingStatsSyncActivity::onEnter() {
  Activity::onEnter();
  toybox::ensureFonts(renderer);
  requestUpdate();
}
void ReadingStatsSyncActivity::onExit() {
  if (crossink) crossink->cancel();
  if (importer) {
    importer->cancel();
    importer.reset();
  }
  if (uploader) {
    uploader->cancel();
    uploader.reset();
  }
  if (progress) {
    progress->cancel();
    progress.reset();
  }
  client.close();
  Activity::onExit();
  if (ownsWifi && !devmode::holdsRadio()) {
    WiFi.disconnect(false);
    silentRestart();
  }
}
const char* ReadingStatsSyncActivity::message() const {
  if (fromCrossInk) {
    switch (result) {
      case Result::Idle:
        return tr(STR_CROSSINK_HELP);
      case Result::Busy:
        return tr(STR_CROSSINK_BUSY);
      case Result::Success:
        return tr(STR_CROSSINK_DONE);
      case Result::Empty:
        return tr(STR_CROSSINK_EMPTY);
      case Result::Unsupported:
        return tr(STR_CROSSINK_LIBRARY);
      case Result::LowMemory:
        return tr(STR_MEMORY_ERROR);
      default:
        return tr(STR_READING_STORAGE_ERROR);
    }
  }
  if (phase == Phase::Progress && result != Result::Idle && result != Result::Busy && result != Result::Success)
    return tr(STR_READING_SYNC_PROGRESS_FAILED);
  switch (result) {
    case Result::Idle:
      return tr(STR_READING_SYNC_HELP);
    case Result::Busy:
      return tr(STR_READING_SYNC_HELP);
    case Result::Success:
      return tr(STR_READING_SYNC_SAFE);
    case Result::NoCredentials:
      return tr(STR_READING_SYNC_NO_CREDS);
    case Result::LocalChanged:
      return tr(STR_READING_SYNC_LOCAL_CHANGED);
    case Result::NewerCache:
      return tr(STR_READING_SYNC_NEWER);
    case Result::Unsupported:
      return tr(STR_READING_SYNC_UNSUPPORTED);
    case Result::InvalidResponse:
      return tr(STR_READING_SYNC_INVALID);
    case Result::LimitExceeded:
      return tr(STR_READING_SYNC_LIMIT);
    case Result::AuthFailed:
      return tr(STR_AUTH_FAILED);
    case Result::LowMemory:
      return tr(STR_MEMORY_ERROR);
    case Result::StorageError:
      return tr(STR_READING_STORAGE_ERROR);
    case Result::Cancelled:
      return tr(STR_CANCEL);
    case Result::Empty:
    case Result::NetworkError:
      return tr(STR_READING_SYNC_FAILED);
  }
  return tr(STR_READING_SYNC_FAILED);
}
void ReadingStatsSyncActivity::done() {
  if (result == Result::Busy) {
    cancelFlag = true;
    return;
  }
  ActivityResult value;
  value.isCancelled = result != Result::Success;
  setResult(std::move(value));
  finish();
}
void ReadingStatsSyncActivity::start() {
  if (result == Result::Busy) return;
  cancelFlag = false;
  lastProgressMs = millis();
  importCounts[0] = 0;
  if (fromCrossInk) {
    crossink = makeUniqueNoThrow<readingstats::crossink::Importer>();
    const auto next = crossink ? crossink->begin() : Result::LowMemory;
    if (!crossink) LOG_ERR("CROSSINK", "OOM: importer");
    RenderLock lock;
    result = next;
    books = 0;
    ready = false;
    requestUpdate();
    return;
  }
}
void ReadingStatsSyncActivity::beginDownload() {
}
bool ReadingStatsSyncActivity::cancelRequest(void* context) {
  auto& self = *static_cast<ReadingStatsSyncActivity*>(context);
  self.mappedInput.update();
  if (self.mappedInput.isPressed(MappedInputManager::Button::Back) ||
      self.mappedInput.wasReleased(MappedInputManager::Button::Back) || self.mappedInput.wasBackGesture())
    self.cancelFlag = true;
  int x = 0, y = 0;
  if (self.mappedInput.wasScreenTapped(x, y)) {
    fui::InputSnapshot input;
    input.touchReleased = true;
    input.touchX = x;
    input.touchY = y;
    if (self.interactions.route(input).action == readingui::ImportDone) self.cancelFlag = true;
  }
  return self.cancelFlag;
}
void ReadingStatsSyncActivity::action(fui::ActionId selected) {
  switch (selected) {
    case readingui::ImportStart:
      start();
      return;
    case readingui::ImportDone:
      done();
      return;
    case readingui::ImportSetup: {
      if (result == Result::Busy) return;
      return;
    }
    default:
      return;
  }
}
void ReadingStatsSyncActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    done();
    return;
  }
  if (fromCrossInk && result == Result::Busy) {
    if (!ready) {
      requestUpdateAndWait();
      return;
    }
    int x = 0, y = 0;
    if (mappedInput.wasScreenTapped(x, y)) {
      fui::InputSnapshot input;
      input.touchReleased = true;
      input.touchX = x;
      input.touchY = y;
      if (interactions.route(input).action == readingui::ImportDone) cancelFlag = true;
    }
    const auto total = crossink->total();
    const auto next = cancelFlag ? Result::Cancelled : crossink->step();
    const auto processed = crossink->processed();
    if (next != Result::Busy && next != Result::Success) crossink->cancel();
    const auto now = millis();
    if (next != Result::Busy || now - lastProgressMs >= 1000) {
      RenderLock lock;
      std::snprintf(importCounts, sizeof(importCounts), tr(STR_CROSSINK_COUNTS), static_cast<unsigned long>(processed),
                    static_cast<unsigned long>(total), static_cast<unsigned long>(crossink->matched()));
      books = processed;
      result = next;
      lastProgressMs = now;
      ready = false;
      requestUpdate();
    }
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    action(result == Result::Success ? readingui::ImportDone : readingui::ImportStart);
    return;
  }
  int x = 0, y = 0;
  if (!ready || !mappedInput.wasScreenTapped(x, y)) return;
  fui::InputSnapshot input;
  input.touchReleased = true;
  input.touchX = x;
  input.touchY = y;
  action(interactions.route(input).action);
}
void ReadingStatsSyncActivity::render(RenderLock&&) {
  renderer.clearScreen();
  auto target = toybox::makeTarget(renderer);
  pixelui::bindFonts(target, renderer, I18N.getLanguage() != Language::EN);
  const fui::InputSnapshot noInput{};
  toybox::Frame frame(target, target.deviceContext(), noInput, interactions);
  toybox::Screen screen(frame);
  readingui::ImportModel model;
  model.state = result == Result::Busy      ? readingui::ImportState::Importing
                : result == Result::Success ? readingui::ImportState::Done
                : result == Result::Idle    ? readingui::ImportState::Ready
                                            : readingui::ImportState::Error;
  model.message = message();
  model.books = books;
  model.progress = phase == Phase::Progress;
  model.setup = !fromCrossInk && (!KOREADER_STORE.hasCredentials() || result == Result::AuthFailed);
  if (fromCrossInk) {
    model.title = tr(STR_CROSSINK_HISTORY);
    model.headline = tr(STR_CROSSINK_HISTORY);
    model.startLabel = tr(STR_CROSSINK_IMPORT_ACTION);
    model.counter = *importCounts ? importCounts : nullptr;
  }
  GUI.applyHeaderStatus(renderer, work.status);
  model.battery = work.status.status.battery.percent;
  readingui::buildImport(screen, model, work);
  ready = true;
  toybox::reportOverflow(interactions, "ReadingStatsImport");
  renderer.displayBuffer();
}
