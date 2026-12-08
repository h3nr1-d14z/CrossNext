#include "XtcReaderActivity.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <TrustedTime.h>

#include <algorithm>
#include <iterator>

#include "CrossPointSettings.h"
#include "ProgressFile.h"
#include "ReaderActivity.h"
#include "ReaderUtils.h"
#include "XtcPageView.h"
#include "XtcReaderChapterSelectionActivity.h"
#include "apps_local/bookprep/OpenedBookPreparationActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookProgress.h"
#include "util/NextBookFinder.h"
#include "util/NextVolume.h"

namespace {
constexpr uint8_t AUTO_TURN_SECONDS[] = {0, 5, 8, 12, 20, 30};
constexpr int MORE_ROWS = 3;  // refresh, auto turn, finish
}  // namespace

void XtcReaderActivity::openTextSettings() {
  ensureCompletionStatus();
  if (!xtc || isAtEndOfBook() || pageSettings) return;
  autoTurn = 0;  // opening the sheet is how a hand stops it
  RenderLock lock;
  readingPace.pause();
  pageSettings = makeUniqueNoThrow<ReaderToolbarUi>(renderer);
  if (!pageSettings) {
    LOG_ERR("XTR", "OOM: page sheet");
    return;
  }
  settingsTab = xtc->getBitDepth() == 1 && !SETTINGS.readerBars.customized ? 1 : 3;
  pageSettings->begin();
  renderPageSettings();
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
void XtcReaderActivity::renderPageSettings() {
  if (!pageSettings) return;
  static constexpr StrId positions[] = {StrId::STR_HIDE, StrId::STR_BOTTOM, StrId::STR_TOP};
  static constexpr StrId refresh[] = {StrId::STR_PAGES_1,  StrId::STR_PAGES_5,  StrId::STR_PAGES_10,
                                      StrId::STR_PAGES_15, StrId::STR_PAGES_30, StrId::STR_NEVER};
  static_assert(std::size(refresh) == CrossPointSettings::REFRESH_FREQUENCY_COUNT);
  auto& model = overlayModel;
  model = {};
  model.textSheet = true;
  auto& text = model.text;
  text.fixed = true;
  text.statusAvailable = xtc && xtc->getBitDepth() == 1 && !SETTINGS.readerBars.customized;
  text.tab = settingsTab;
  text.contentsAvailable = !xtc->getChapters().empty();
  text.listContext = this;
  text.listPage = settingsPage;
  text.listCount = settingsTab == 2 ? xtc->getChapters().size() : MORE_ROWS;
  text.listLabel = [](const void* context, int n, char* out, size_t size) {
    const auto* self = static_cast<const XtcReaderActivity*>(context);
    std::snprintf(out, size, "%s",
                  self->settingsTab == 2 ? self->xtc->getChapters()[n].name.c_str()
                  : n == 0               ? tr(STR_REFRESH_FREQ)
                  : n == 1               ? tr(STR_AUTO_TURN)
                                         : I18N.get(self->completionMenuLabelId()));
  };
  text.listCheck = [](const void* context, int n) {
    const auto* self = static_cast<const XtcReaderActivity*>(context);
    (void)self;
    (void)n;
    return -1;
  };
  text.listValue = [](const void* context, int n, char* out, size_t size) {
    const auto* self = static_cast<const XtcReaderActivity*>(context);
    if (self->settingsTab == 3 && n == 0) std::snprintf(out, size, "%s", self->overlayModel.text.refresh);
    if (self->settingsTab == 3 && n == 1) {
      if (self->autoTurn)
        std::snprintf(out, size, "%u s", unsigned(AUTO_TURN_SECONDS[self->autoTurn]));
      else
        std::snprintf(out, size, "%s", tr(STR_STATE_OFF));
    }
  };
  text.placement = I18N.get(positions[SETTINGS.xtcStatusBarMode % 3]);
  text.refresh = I18N.get(refresh[SETTINGS.refreshFrequency % CrossPointSettings::REFRESH_FREQUENCY_COUNT]);
  text.percentage = SETTINGS.statusBarBookProgressPercentage;
  text.night = SETTINGS.screenInverted;
  pageSettings->setModel(model);
  pageSettings->render();
}

bool XtcReaderActivity::loadBook() {
  auto loadedXtc = makeUniqueNoThrow<Xtc>(bookPath, "/.crosspoint", SETTINGS.xtcCoverRotation != 0);
  if (!loadedXtc) {
    LOG_ERR("XTR", "Failed to allocate XTC object");
    return false;
  }
  if (!loadedXtc->load()) {
    LOG_ERR("XTR", "Failed to load XTC");
    return false;
  }
  xtc = std::move(loadedXtc);
  xtc->setupCacheDir();
  loadProgress();
  if (SETTINGS.prepareBookOnOpen) {
    if (auto preparation = bookprep::onOpen(renderer, mappedInput, xtc))
      startActivityForResult(std::move(preparation), [this](const ActivityResult&) { requestUpdate(); });
  }
  return true;
}

void XtcReaderActivity::openChapterSelection() {
  if (xtc && xtc->hasChapters() && !xtc->getChapters().empty()) {
    const auto origin = currentPage;
    startActivityForResult(std::make_unique<XtcReaderChapterSelectionActivity>(renderer, mappedInput, xtc, currentPage),
                           [this, origin](const ActivityResult& result) {
                             if (!result.isCancelled) {
                               RenderLock lock;
                               rememberContentsPosition({0, origin});
                               currentPage = std::get<PageResult>(result.data).page;
                               requestUpdate();
                             }
                           });
  }
}

bool XtcReaderActivity::handleFormatInput() {
  if (!xtc) {
    return false;
  }

  if (pageSettings) {
    autoTurnFrom = millis();
    const auto routed = pageSettings->route(mappedInput);
    int swipeStep = 0;
    if (settingsTab == 2 || settingsTab == 3) {
      switch (mappedInput.wasSwipe()) {
        case MappedInputManager::SwipeDir::Left:
          swipeStep = 1;
          break;
        case MappedInputManager::SwipeDir::Right:
          swipeStep = -1;
          break;
        case MappedInputManager::SwipeDir::None:
        case MappedInputManager::SwipeDir::Up:
        case MappedInputManager::SwipeDir::Down:
          break;
      }
    }
    if (routed.event == ReaderToolbarUi::Event::Dismiss ||
        (!swipeStep && mappedInput.wasReleased(MappedInputManager::Button::Back)) ||
        mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
        mappedInput.wasSwipe() == MappedInputManager::SwipeDir::Down) {
      RenderLock lock;
      pageSettings.reset();
      requestUpdate();
      return true;
    }
    if (routed.event == ReaderToolbarUi::Event::Tool) {
      RenderLock lock;
      settingsTab = std::clamp(routed.value, 1, 3);
      settingsPage = 0;
      pageSettings->begin();
      renderPageSettings();
      renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      return true;
    }
    if (routed.event == ReaderToolbarUi::Event::Row || swipeStep) {
      if (!swipeStep && settingsTab == 3 && routed.value == readertext::MorePick + MORE_ROWS - 1) {
        {
          RenderLock lock;
          pageSettings.reset();
        }
        requestFinishBook();
        return true;
      }
      {
        RenderLock lock;
        int control = routed.value;
        if (swipeStep || control == readertext::SheetPrevious || control == readertext::SheetNext) {
          const int count = settingsTab == 2 ? xtc->getChapters().size() : MORE_ROWS;
          const int capacity = readertext::sheetRowsPerPage(pageSettings->uiTarget.deviceContext(), true);
          const int step = swipeStep ? swipeStep : (control == readertext::SheetNext ? 1 : -1);
          const int page = std::clamp(settingsPage + step, 0, std::max(0, (count - 1) / capacity));
          if (page == settingsPage) return true;
          settingsPage = page;
          pageSettings->begin();
          renderPageSettings();
          renderer.displayBuffer(HalDisplay::FAST_REFRESH);
          return true;
        }
        if (settingsTab == 2 && control >= readertext::ChapterPick) {
          const int n = control - readertext::ChapterPick;
          if (n < int(xtc->getChapters().size())) {
            rememberContentsPosition({0, currentPage});
            currentPage = xtc->getChapters()[n].startPage;
            pageSettings.reset();
            requestUpdate();
          }
          return true;
        }
        if (settingsTab == 3 && control == readertext::MorePick + 1) {
          autoTurn = (autoTurn + 1) % std::size(AUTO_TURN_SECONDS);
          pageSettings->begin();
          renderPageSettings();
          renderer.displayBuffer(HalDisplay::FAST_REFRESH);
          return true;
        }
        if (settingsTab == 3 && control >= readertext::MorePick && control < readertext::MorePick + 1)
          control = readertext::Refresh;
        switch (control) {
          case readertext::Placement:
            if (xtc->getBitDepth() != 1) return true;
            SETTINGS.xtcStatusBarMode = (SETTINGS.xtcStatusBarMode + 1) % 3;
            break;
          case readertext::Percentage:
            if (xtc->getBitDepth() != 1) return true;
            SETTINGS.statusBarBookProgressPercentage = !SETTINGS.statusBarBookProgressPercentage;
            if (SETTINGS.statusBarBookProgressPercentage &&
                SETTINGS.xtcStatusBarMode == CrossPointSettings::XTC_STATUS_BAR_HIDE)
              SETTINGS.xtcStatusBarMode = CrossPointSettings::XTC_STATUS_BAR_BOTTOM;
            break;
          case readertext::Night:
            SETTINGS.screenInverted = !SETTINGS.screenInverted;
            renderer.promoteNextRefresh(HalDisplay::FULL_REFRESH);
            break;
          case readertext::Refresh:
            SETTINGS.refreshFrequency = (SETTINGS.refreshFrequency + 1) % CrossPointSettings::REFRESH_FREQUENCY_COUNT;
            break;
          default:
            return true;
        }
      }
      SETTINGS.saveToFile();
      requestUpdate();
    }
    return true;
  }

  const bool touchMenu = ReaderUtils::isTouchMenuGesture(renderer, mappedInput);
  if (autoTurn) {
    if (touchMenu || mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
        mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      autoTurn = 0;
      if (touchMenu) haptic_feedback::touchAction();
      return true;
    }
    // Counted from the moment the page is up, whoever turned it.
    if (RenderLock::peek() || renderedPage != currentPage || autoTurnPage != currentPage) {
      if (renderedPage == currentPage) autoTurnPage = currentPage;
      autoTurnFrom = millis();
    } else if (millis() - autoTurnFrom >= AUTO_TURN_SECONDS[autoTurn] * 1000UL) {
      // Stops on the last page, so a reader left alone goes to sleep.
      if (currentPage + 1 >= xtc->getPageCount()) {
        autoTurn = 0;
      } else {
        notePageTurn(true, pageTurn(true));
        requestUpdate();
        return true;
      }
    }
  }

  // Enter chapter selection activity on Confirm release or touch menu gesture
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) || touchMenu) {
    if (touchMenu && xtc->hasChapters() && !xtc->getChapters().empty()) haptic_feedback::touchAction();
    openChapterSelection();
    return true;
  }
  return false;
}

void XtcReaderActivity::applyInitialOrientation() { ReaderActivity::applyInitialOrientation(); }

void XtcReaderActivity::renderBook() {
  if (!xtc) {
    return;
  }

  renderPage();
  // Already turned again: the render that follows saves the newer position.
  if (renderedPage == currentPage || isAtEndOfBook()) saveProgress();
  if (pageSettings) {
    renderPageSettings();
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  }
}

XtcReaderActivity::StatusBarInfo XtcReaderActivity::getStatusBarInfo() const {
  const auto sb = SETTINGS.statusBarSpec();
  const int bookPageCount = static_cast<int>(xtc->getPageCount());
  const int bookPage = static_cast<int>(currentPage) + 1;
  std::string title = sb.titleMode == CrossPointSettings::STATUS_BAR_TITLE::BOOK_TITLE ? xtc->getTitle() : "";

  if (!xtc->hasChapters()) {
    return StatusBarInfo{bookPage, bookPageCount, std::move(title)};
  }

  const auto& chapters = xtc->getChapters();
  const auto chapterIt = std::find_if(chapters.begin(), chapters.end(), [this](const xtc::ChapterInfo& chapter) {
    return currentPage >= chapter.startPage && currentPage <= chapter.endPage;
  });

  if (chapterIt == chapters.end() || chapterIt->endPage < chapterIt->startPage) {
    return StatusBarInfo{bookPage, bookPageCount, std::move(title)};
  }

  if (sb.titleMode == CrossPointSettings::STATUS_BAR_TITLE::CHAPTER_TITLE) {
    title = chapterIt->name.empty() ? tr(STR_UNNAMED) : chapterIt->name;
  }

  return StatusBarInfo{static_cast<int>(currentPage - chapterIt->startPage) + 1,
                       static_cast<int>(chapterIt->endPage - chapterIt->startPage) + 1, std::move(title)};
}

void XtcReaderActivity::renderStatusBarOverlay(GfxRenderer& renderer, const StatusBarOverlayPosition position) const {
  const auto sb = SETTINGS.statusBarSpec();
  const bool drawBottom = sb.xtcMode == CrossPointSettings::XTC_STATUS_BAR_MODE::XTC_STATUS_BAR_BOTTOM &&
                          position == StatusBarOverlayPosition::Bottom;
  const bool drawTop = sb.xtcMode == CrossPointSettings::XTC_STATUS_BAR_MODE::XTC_STATUS_BAR_TOP &&
                       position == StatusBarOverlayPosition::Top;
  if (!drawBottom && !drawTop) {
    return;
  }

  const int statusBarHeight = UITheme::getInstance().getStatusBarHeight();
  if (statusBarHeight <= 0) {
    return;
  }

  int orientedMarginTop, orientedMarginRight, orientedMarginBottom, orientedMarginLeft;
  renderer.getOrientedViewableTRBL(&orientedMarginTop, &orientedMarginRight, &orientedMarginBottom,
                                   &orientedMarginLeft);

  int clearY;
  int paddingBottom = 0;
  if (position == StatusBarOverlayPosition::Bottom) {
    clearY = renderer.getScreenHeight() - orientedMarginBottom - statusBarHeight - 4;
    if (clearY < 0) {
      clearY = 0;
    }
  } else {
    clearY = orientedMarginTop;
    paddingBottom = renderer.getScreenHeight() - statusBarHeight - orientedMarginBottom - orientedMarginTop - 4;
  }
  const int clearHeight = position == StatusBarOverlayPosition::Bottom
                              ? renderer.getScreenHeight() - orientedMarginBottom - clearY
                              : statusBarHeight + 4;
  if (clearHeight > 0) {
    renderer.fillRect(0, clearY, renderer.getScreenWidth(), clearHeight, false);
  }

  const int pageCount = static_cast<int>(xtc->getPageCount());
  const int displayPage = static_cast<int>(currentPage) + 1;
  const float progress = pageCount > 0 ? (static_cast<float>(displayPage) * 100.0f) / pageCount : 0.0f;
  const auto pageInfo = getStatusBarInfo();
  GUI.drawStatusBar(renderer, progress, pageInfo.currentPage, pageInfo.pageCount, pageInfo.title, paddingBottom);
}

void XtcReaderActivity::renderConfiguredBars() {
  if (SETTINGS.xtcStatusBarMode == CrossPointSettings::XTC_STATUS_BAR_HIDE) return;
  const auto& bars = SETTINGS.readerBars;
  if (!bars.top.hasText() && !bars.bottom.hasText() && !bars.top.progressHeight() && !bars.bottom.progressHeight())
    return;
  readerbars::Data data;
  const bool needsTitle = SETTINGS.readerBars.top.contains(readerbars::Item::Book) ||
                          SETTINGS.readerBars.bottom.contains(readerbars::Item::Book);
  if (needsTitle && !barBookTitleLoaded) {
    readerbars::copyLabel(barBookTitle, xtc->getTitle().c_str());
    barBookTitleLoaded = true;
  }
  data.book = barBookTitle;
  data.page = static_cast<int>(currentPage) + 1;
  data.pages = static_cast<int>(xtc->getPageCount());
  data.percent = data.pages > 0 ? data.page * 100.0f / data.pages : 0;
  uint32_t chapterEnd = 0;
  if (xtc->hasChapters()) {
    const auto& chapters = xtc->getChapters();
    const auto chapter = std::find_if(chapters.begin(), chapters.end(), [this](const xtc::ChapterInfo& item) {
      return currentPage >= item.startPage && currentPage <= item.endPage;
    });
    if (chapter != chapters.end()) {
      data.chapter = chapter->name.c_str();
      data.page = currentPage - chapter->startPage + 1;
      data.pages = chapter->endPage - chapter->startPage + 1;
      chapterEnd =
          static_cast<uint32_t>(uint64_t(chapter->endPage + 1) * readerbars::Pace::UNITS / xtc->getPageCount());
    }
  }
  if (SETTINGS.readerBars.needsPace() && xtc->getPageCount()) {
    pacePosition = static_cast<uint32_t>(uint64_t(currentPage) * readerbars::Pace::UNITS / xtc->getPageCount());
    data.timeBook = readingPace.remaining(pacePosition);
    if (chapterEnd) data.timeChapter = readingPace.remaining(pacePosition, chapterEnd);
  }
  drawConfiguredBars(data);
}

size_t XtcReaderActivity::pageBufferSize() const {
  const size_t width = xtc->getPageWidth(), height = xtc->getPageHeight();
  return xtc->getBitDepth() == 2 ? width * ((height + 7) / 8) * 2 : (width + 7) / 8 * height;
}

// Reads the next page in the reading direction once this one is on the panel.
// PSRAM boards only: elsewhere a retained page would starve the heap.
void XtcReaderActivity::schedulePrefetch(const uint32_t previousPage) {
#ifdef BOARD_HAS_PSRAM
  const bool backward = previousPage != UINT32_MAX && renderedPage < previousPage;
  if (backward && renderedPage == 0) return;
  const uint32_t target = backward ? renderedPage - 1 : renderedPage + 1;
  if (target >= xtc->getPageCount()) return;
  prefetchPage = target;
  prefetchBuffer.reset();
  activityManager.requestIdleWork(*this);
#else
  (void)previousPage;
#endif
}

void XtcReaderActivity::runIdleWork() {
  if (!xtc || prefetchBuffer || prefetchPage >= xtc->getPageCount()) return;
  const size_t size = pageBufferSize();
  auto buffer = makeUniqueNoThrow<uint8_t[]>(size);
  // A failure is reported when the page is actually opened.
  if (buffer && xtc->loadPage(prefetchPage, buffer.get(), size)) prefetchBuffer = std::move(buffer);
}

void XtcReaderActivity::renderPage() {
  // The input task can turn the page while this one is still being painted.
  const uint32_t page = currentPage;
  const uint32_t previousPage = renderedPage;
  renderedPage = page;
  const uint16_t pageWidth = xtc->getPageWidth();
  const uint16_t pageHeight = xtc->getPageHeight();
  const uint8_t bitDepth = xtc->getBitDepth();

  const size_t bufferSize = pageBufferSize();
  auto pageBuffer = std::move(prefetchBuffer);
  const bool prefetched = pageBuffer && prefetchPage == page;
  prefetchPage = UINT32_MAX;
  if (!pageBuffer) pageBuffer = makeUniqueNoThrow<uint8_t[]>(bufferSize);
  if (!pageBuffer) {
    LOG_ERR("XTR", "Failed to allocate page buffer (%lu bytes)", bufferSize);
    renderer.clearScreen();
    renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_MEMORY_ERROR), true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  const size_t bytesRead = prefetched ? bufferSize : xtc->loadPage(page, pageBuffer.get(), bufferSize);
  if (bytesRead == 0) {
    LOG_ERR("XTR", "Failed to load page %lu: bufferSize=%lu bitDepth=%u error=%s", page, bufferSize,
            bitDepth, xtc::errorToString(xtc->getLastError()));
    renderer.clearScreen();
    renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_PAGE_LOAD_ERROR), true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  renderer.clearScreen();

  int top, right, bottom, left;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  if (bitDepth == 1 && SETTINGS.readerBars.customized &&
      SETTINGS.xtcStatusBarMode != CrossPointSettings::XTC_STATUS_BAR_HIDE) {
    top += UITheme::getReaderTopBarHeight();
    bottom += UITheme::getStatusBarHeight();
  } else if (bitDepth == 1 && !SETTINGS.readerBars.customized) {
    const int statusHeight = UITheme::getInstance().getStatusBarHeight();
    if (statusHeight > 0) {
      const auto placement = SETTINGS.statusBarSpec().xtcMode;
      if (placement == CrossPointSettings::XTC_STATUS_BAR_TOP) top += statusHeight + 4;
      if (placement == CrossPointSettings::XTC_STATUS_BAR_BOTTOM) bottom += statusHeight + 4;
    }
  }
  const auto view = xtcview::fit(pageWidth, pageHeight, renderer.getScreenWidth(), renderer.getScreenHeight(), top,
                                 right, bottom, left);
  auto getPixelValue = [&](int x, int y) {
    return xtcview::pixel(pageBuffer.get(), pageWidth, pageHeight, bitDepth, view.sourceX(x), view.sourceY(y));
  };

  const bool directCopy = renderer.getOrientation() == GfxRenderer::Portrait && view.width == pageWidth &&
                          view.height == pageHeight;
  auto drawGrayPass = [&](xtcview::GrayPass pass) {
    if (directCopy && xtcview::blitGrayPortrait(pageBuffer.get(), pageWidth, pageHeight, view.x, view.y,
                                                renderer.getFrameBuffer(), renderer.getDisplayWidthBytes(),
                                                renderer.getDisplayHeight(), pass))
      return;
    for (int y = 0; y < view.height; ++y) {
      for (int x = 0; x < view.width; ++x) {
        const uint8_t value = getPixelValue(x, y);
        const bool draw = pass == xtcview::GrayPass::Base  ? value >= 1
                          : pass == xtcview::GrayPass::Lsb ? value == 1
                                                           : value == 1 || value == 2;
        if (draw) renderer.drawPixel(view.x + x, view.y + y, pass == xtcview::GrayPass::Base);
      }
    }
  };

  if (bitDepth == 2) {
    drawGrayPass(xtcview::GrayPass::Base);

    renderContentsReturn();
    if (pagesUntilFullRefresh <= 1) {
      // Periodic ghost cleanup: scrub via the normal path, then run the
      // settle flavor of the grayscale base pass (DTM planes are equal after
      // the display sync, so only the gentle reinforcement cells fire).
      // Combined-base panels (Paper Mono) instead defer the base so the gray
      // planes below join it in one waveform.
      if (renderer.grayscaleCapabilities().base == HalDisplay::GrayscaleBase::Combined) {
        renderer.displayGrayscaleBase(HalDisplay::HALF_REFRESH);
      } else {
        renderer.displayBuffer(HalDisplay::HALF_REFRESH);
        renderer.preconditionGrayscale();
      }
      pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
    } else {
      renderer.displayGrayscaleBase(HalDisplay::FAST_REFRESH);
      pagesUntilFullRefresh--;
    }

    // Turned again while the black-and-white base was going up: the panel and
    // framebuffer already agree on that base, so drop the gray pass and let the
    // next page start now. A combined base has not been painted yet.
    if (currentPage != page && renderer.grayscaleCapabilities().base != HalDisplay::GrayscaleBase::Combined) {
      markPageRendered();
      return;
    }

    renderer.clearScreen(0x00);
    drawGrayPass(xtcview::GrayPass::Lsb);
    renderContentsReturn(true);
    renderer.copyGrayscaleLsbBuffers();

    renderer.clearScreen(0x00);
    drawGrayPass(xtcview::GrayPass::Msb);
    renderContentsReturn(true);
    renderer.copyGrayscaleMsbBuffers();

    renderer.displayGrayBuffer();

    renderer.clearScreen();
    drawGrayPass(xtcview::GrayPass::Base);

    renderContentsReturn();
    renderer.cleanupGrayscaleWithFrameBuffer();

    LOG_DBG("XTR", "Rendered page %lu/%lu (2-bit grayscale)", page + 1, xtc->getPageCount());
    markPageRendered();
    schedulePrefetch(previousPage);
    return;
  } else {
    for (int y = 0; y < view.height; ++y) {
      for (int x = 0; x < view.width; ++x) {
        if (getPixelValue(x, y)) renderer.drawPixel(view.x + x, view.y + y, true);
      }
    }
  }

  if (SETTINGS.readerBars.customized) {
    renderConfiguredBars();
  } else if (SETTINGS.statusBarSpec().xtcMode == CrossPointSettings::XTC_STATUS_BAR_MODE::XTC_STATUS_BAR_TOP) {
    renderStatusBarOverlay(renderer, StatusBarOverlayPosition::Top);
  } else {
    renderStatusBarOverlay(renderer, StatusBarOverlayPosition::Bottom);
  }

  renderContentsReturn();
  ReaderUtils::displayWithRefreshCycle(renderer, pagesUntilFullRefresh);

  LOG_DBG("XTR", "Rendered page %lu/%lu (%u-bit)", page + 1, xtc->getPageCount(), bitDepth);
  markPageRendered();
  schedulePrefetch(previousPage);
}

void XtcReaderActivity::restoreContentsPosition(ContentsPosition position) { currentPage = position.page; }

bool XtcReaderActivity::pageTurn(bool isForward) {
  if (!xtc) return false;
  if (isForward) {
    if (currentPage < xtc->getPageCount()) {
      currentPage++;
      return true;
    }
  } else {
    if (currentPage > 0) {
      currentPage--;
      return true;
    }
  }
  return false;
}

bool XtcReaderActivity::skipPages(int amount) {
  if (!xtc) return false;
  int newPage = static_cast<int>(currentPage) + amount;
  if (newPage < 0) newPage = 0;
  if (newPage > static_cast<int>(xtc->getPageCount())) newPage = static_cast<int>(xtc->getPageCount());
  if (newPage != static_cast<int>(currentPage)) {
    currentPage = static_cast<uint32_t>(newPage);
    return true;
  }
  return false;
}

bool XtcReaderActivity::isAtEndOfBook() const { return xtc && currentPage >= xtc->getPageCount(); }

bool XtcReaderActivity::saveFinishedPosition() {
  if (!xtc || !xtc->getPageCount()) return false;
  const uint32_t page = xtc->getPageCount();
  uint8_t data[4];
  for (int n = 0; n < 4; ++n) data[n] = static_cast<uint8_t>(page >> (8 * n));
  if (!ProgressFile::writeAtomic(xtc->getCachePath(), data, sizeof(data))) return false;
  publishBookProgress(bookPath, 100);
  currentPage = lastSavedPage = page;
  pageSettings.reset();
  return true;
}

bool XtcReaderActivity::openNextVolume() {
  // Volumes of one series sit side by side in a folder, named by number.
  const auto candidates = NextBookFinder::findNextBooks(bookPath, 1);
  const size_t nameStart = bookPath.find_last_of('/') + 1;
  if (candidates.empty() || !FsHelpers::hasXtcExtension(candidates.front()) ||
      !nextvolume::follows(std::string_view{bookPath}.substr(nameStart), candidates.front()))
    return false;

  auto next =
      ReaderActivity::create(renderer, mappedInput, bookPath.substr(0, nameStart) + candidates.front(), false);
  if (!next) return false;
  {
    // What the end screen would have recorded on its way to the panel.
    RenderLock lock(*this);
    saveProgress();
    readerSession.onRenderComplete(millis(), trustedtime::trustedNow(), getProgressBasisPoints());
    endRenderedPending.store(true, std::memory_order_release);
  }
  recordEndOfBook();
  activityManager.replaceActivity(std::move(next));
  return true;
}

void XtcReaderActivity::onReturnFromEndOfBook() {
  if (xtc && xtc->getPageCount() > 0) {
    currentPage = xtc->getPageCount() - 1;
  } else {
    currentPage = 0;
  }
}

void XtcReaderActivity::saveProgress() const {
  if (!xtc || currentPage == lastSavedPage) return;
  uint8_t data[4];
  data[0] = currentPage & 0xFF;
  data[1] = (currentPage >> 8) & 0xFF;
  data[2] = (currentPage >> 16) & 0xFF;
  data[3] = (currentPage >> 24) & 0xFF;
  if (!ProgressFile::writeAtomic(xtc->getCachePath(), data, sizeof(data))) {
    LOG_ERR("XTC", "Failed to save progress: page %lu", currentPage);
  } else {
    lastSavedPage = currentPage;
    publishBookProgress(bookPath, std::clamp<int>(xtc->calculateProgress(currentPage), 0, 100));
  }
}

void XtcReaderActivity::loadProgress() {
  if (!xtc) return;
  HalFile f;
  if (Storage.openFileForRead("XTC", xtc->getCachePath() + "/progress.bin", f)) {
    uint8_t data[4];
    if (f.read(data, 4) == 4) {
      currentPage = data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24);
      if (currentPage > xtc->getPageCount() && xtc->getPageCount() > 0) {
        currentPage = xtc->getPageCount() - 1;
      }
      LOG_DBG("XTC", "Loaded progress: page %lu/%lu", currentPage + 1, xtc->getPageCount());
    }
  }
}

ScreenshotInfo XtcReaderActivity::getScreenshotInfo() const {
  ScreenshotInfo info;
  info.readerType = ScreenshotInfo::ReaderType::Xtc;
  if (xtc) {
    const std::string t = xtc->getTitle();
    snprintf(info.title, sizeof(info.title), "%s", t.c_str());
    const uint32_t pageCount = xtc->getPageCount();
    info.totalPages = pageCount;
    uint32_t clampedPage = (pageCount > 0 && currentPage >= pageCount) ? pageCount - 1 : currentPage;
    info.progressPercent = isAtEndOfBook() ? 100 : pageCount > 0 ? xtc->calculateProgress(clampedPage) : 0;
    info.currentPage = static_cast<int>(clampedPage) + 1;
  } else {
    info.currentPage = currentPage + 1;
  }
  return info;
}
