#pragma once

#include <Xtc.h>

#include <memory>
#include <string>

#include "ReaderActivity.h"
#include "ReaderToolbarUi.h"

class XtcReaderActivity final : public ReaderActivity {
  std::shared_ptr<Xtc> xtc;
  uint32_t currentPage = 0;
  char barBookTitle[64]{};
  bool barBookTitleLoaded = false;
  mutable uint32_t lastSavedPage = UINT32_MAX;
  std::unique_ptr<ReaderToolbarUi> pageSettings;
  // The page the last render drew, and the neighbour read ahead while it is
  // being looked at. Touched only under RenderLock.
  uint32_t renderedPage = UINT32_MAX;
  uint32_t prefetchPage = UINT32_MAX;
  std::unique_ptr<uint8_t[]> prefetchBuffer;
  ReaderToolbarUi::Model overlayModel;
  int settingsTab = 0, settingsPage = 0;
  void renderPageSettings();
  uint8_t autoTurn = 0;  // index into AUTO_TURN_SECONDS, 0 is off
  uint32_t autoTurnPage = UINT32_MAX;
  unsigned long autoTurnFrom = 0;

  enum class StatusBarOverlayPosition { Bottom, Top };
  struct StatusBarInfo {
    int currentPage;
    int pageCount;
    std::string title;
  };

  void renderPage();
  size_t pageBufferSize() const;
  void schedulePrefetch(uint32_t previousPage);
  void runIdleWork() override;
  void renderConfiguredBars();
  void openChapterSelection();
  void restoreContentsPosition(ContentsPosition position) override;
  ContentsPosition contentsPagePosition() const override { return {0, currentPage}; }
  void renderStatusBarOverlay(GfxRenderer& renderer, StatusBarOverlayPosition position) const;
  StatusBarInfo getStatusBarInfo() const;
  void saveProgress() const;
  void loadProgress();

  bool loadBook() override;
  bool saveFinishedPosition() override;
  bool openNextVolume() override;
  std::string getBookTitle() const override { return xtc ? xtc->getTitle() : ""; }
  std::string getBookAuthor() const override { return xtc ? xtc->getAuthor() : ""; }
  std::string getBookThumbBmpPath() const override { return xtc ? xtc->getThumbBmpPath() : ""; }
  bool handleFormatInput() override;
  bool preventAutoSleep() override { return autoTurn != 0; }
  bool hasReadingOverlay() const override { return pageSettings || ReaderActivity::hasReadingOverlay(); }
  void renderBook() override;
  void applyInitialOrientation() override;

 public:
  explicit XtcReaderActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string bookPath,
                             bool allowFastInitialRefresh)
      : ReaderActivity("XtcReader", renderer, mappedInput, std::move(bookPath), allowFastInitialRefresh) {}
  ~XtcReaderActivity() override = default;

  bool pageTurn(bool isForward) override;
  void openTextSettings() override;
  bool skipPages(int amount) override;
  bool isAtEndOfBook() const override;
  void onReturnFromEndOfBook() override;

  ScreenshotInfo getScreenshotInfo() const override;
};
