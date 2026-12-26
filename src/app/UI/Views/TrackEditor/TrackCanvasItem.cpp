#include "TrackCanvasItem.h"
#include "ClipHandleGeometry.h"
#include "TrackClipGesture.h"
#include "TrackClipLayer.h"
#include "TrackClipPaintCache.h"
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Views/Common/EditorViewportController.h"
#include "UI/Views/Common/EdgeAutoScroller.h"
#include <lite/Core/SingletonRegistry.h>
#include "UI/Views/Common/EditorRoundedRect.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Views/Common/EditorScrollBars.h"
#include <lite/Support/ObjectContext.h>

#include "Controller/AudioDecodingController.h"
#include "Controller/EditorViewController.h"
#include "Controller/PlaybackController.h"
#include "Controller/TrackController.h"
#include "Global/AppGlobal.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "Modules/Import/ExternalFileClassifier.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Views/Common/TimelineLineEmitter.h"
#include "UI/Views/Common/AutoPageTurnAnimator.h"
#include "UI/Views/Common/AutoPageTurnUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorResizeUtils.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"
#include "UI/Views/Common/EditorWheelController.h"
#include "UI/Views/Common/ClipTitleInlineEdit.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/MusicBase/TimelineSnapUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QGuiApplication>
#include <QStyleHints>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QLocale>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QQuickWindow>
#include <QSet>
#include <QTabletEvent>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

using namespace TracksEditorGlobal;

class TrackCanvasItem::Private {
public:
    explicit Private(TrackCanvasItem &item)
        : context(SingletonRegistry::current()), viewport(nullptr),
          autoPageTurnAnimator(&viewport),
          glyphAtlas(QSize(1024, 1024), 4), gesture(item, viewport), clips(viewport, gesture) {
    }

    const SingletonRegistry::Context context;
    QPointer<QQuickWindow> watched;
    QMetaObject::Connection visibility, active;
    bool presentationEnabled = true;
    EditorViewportController viewport;
    AutoPageTurnAnimator autoPageTurnAnimator;
    std::optional<QPointF> pendingCenter;
    std::unique_ptr<EditorWheelController> wheelController;
    EditorTouchController *touchController = nullptr;
    EditorPenController *penController = nullptr;
    // Last known pointer position in item coordinates. Timer-driven auto
    // scroll must read this instead of QCursor::pos(), which does not move
    // with a finger.
    QPointF lastPointerPosition;
    EditorGlyphAtlas glyphAtlas;
    TrackClipPaintCache clipPaint;
    std::optional<TrackClipRenderer::PianoRollPreview> pianoRollPreview;
    QImage clipMuteIcon;
    // Shared inline rename session for clip titles (see ClipTitleInlineEdit).
    ClipTitleInlineEdit *titleEditor = nullptr;
    // Viewport offset when the title editor was anchored. Used to tell a real
    // content move from a host resize, which must keep the editor.
    QPointF titleEditOffset;
    // Rebuilds the frame while a visible clip is still loading. The loading ring turns by clock and
    // the snapshots are rebuilt each frame, so nothing would move without this ticker.
    QTimer hintTicker;
    double playbackPosition = 0.0;
    double lastPlaybackPosition = 0.0;
    RasterCoordinates pixels;
    bool autoTurnPage = true;
    bool autoPageTurnAvailable = false;
    int baseSceneLength = 0;
    int sceneLengthExtension = 0;
    bool externalDragActive = false;
    std::optional<TrackDropSlot> dropSlot;
    EdgeAutoScroller edgeAutoScroller;
    QPointF dropDragStartPos;
    bool dropScrollDistanceReached = false;

    QColor backgroundColor{30, 32, 36};
    QColor barLineColor{8, 9, 10};
    QColor beatLineColor{22, 25, 28};
    QColor commonLineColor{28, 32, 36};
    QColor playPosIndicatorColor{200, 200, 200};
    QColor lastPlayPosIndicatorColor{160, 160, 160};
    QColor selectedTrackColor{0x31, 0x35, 0x3F};
    QColor clipSelectedBorderColor{255, 255, 255};
    QColor clipHandleFillColor{230, 231, 235};
    QColor clipHandleBorderColor{0, 0, 0};
    QColor clipHandleGripColor{0, 0, 0};
    QColor rubberBandBorderColor{155, 186, 255, 200};
    QColor rubberBandFillColor{155, 186, 255, 64};
    QColor dropHighlightColor{0xA9, 0xC4, 0xFF, 0x50};
    QColor dropIndicatorColor{200, 200, 200};

    std::optional<TrackSplitPreviewData> splitPreview;
    bool clipHandlesShown = false;
    TrackClipGesture gesture;
    TrackClipLayer clips;
};

TrackCanvasItem::TrackCanvasItem(QQuickItem *parent)
    : EditorCanvasItem(parent), EditorTouchTarget(this), d(std::make_unique<Private>(*this)) {
    ObjectContext::bind(this);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setFlag(ItemAcceptsDrops);
    setActiveFocusOnTab(true);
    d->viewport.setPixelsPerQuarterNote(pixelsPerQuarterNote);
    d->viewport.setScaleBounds(0.0001, 10000.0, 0.575, 8.0);
    d->viewport.setEnsureContentFillsViewport(true, false);
    d->baseSceneLength = std::max(0, appStatus->projectEditableLength.get());
    d->viewport.setContentTickRange(0.0, effectiveSceneLength());
    d->autoPageTurnAnimator.setMode(appOptions->appearance()->autoPageTurnAnimation);
    d->autoPageTurnAnimator.setRatioPercent(appOptions->appearance()->autoPageTurnRatioPercent);
    // One extra unit for the virtual append slot at the bottom of the canvas
    d->viewport.setVerticalContent(appModel->tracks().size() + 1, trackHeight);
    d->wheelController = std::make_unique<EditorWheelController>(&d->viewport, this, this);
    d->touchController = new EditorTouchController(this, this);
    d->penController = new EditorPenController(this, this);

    // Inline clip title rename. The session commits itself; the canvas only
    // keeps the snapshot's painted title in step with it.
    d->titleEditor = new ClipTitleInlineEdit(this);
    connect(d->titleEditor, &ClipTitleInlineEdit::sessionFinished, this, [this](const int clipId) {
        if (d->clips.editingTitle() != clipId)
            return;
        d->clips.setEditingTitle(-1);
        scheduleSnapshot();
    });
    // Every external event that moves the target ends the session. Zoom always
    // does, because the band scales with the content. A plain host resize does
    // not: the viewport controller keeps the offset across one, and Windows
    // resizes the foreground window to make room for the touch keyboard, so
    // only an offset that actually moved may close the editor.
    connect(&d->viewport, &EditorViewportController::scaleChanged, this,
            &TrackCanvasItem::finishClipTitleEditing);
    connect(&d->viewport, &EditorViewportController::viewportChanged, this, [this] {
        if (d->titleEditor && d->titleEditor->isEditing() &&
            d->viewport.offset() != d->titleEditOffset) {
            finishClipTitleEditing();
        }
        d->titleEditOffset = d->viewport.offset();
    });

    connect(&d->viewport, &EditorViewportController::scaleChanged, this,
            &TrackCanvasItem::scaleChanged);
    connect(&d->viewport, &EditorViewportController::timeRangeChanged, this,
            &TrackCanvasItem::timeRangeChanged);
    connect(&d->viewport, &EditorViewportController::timeRangeChanged, this,
            &TrackCanvasItem::updateAutoPageTurnAvailability);
    connect(&d->viewport, &EditorViewportController::scrollChanged, this,
            [this](const double, const double vertical) {
                emit verticalOffsetChanged(vertical);
                emit visibleRectChanged(logicalVisibleRect());
            });
    connect(&d->viewport, &EditorViewportController::viewportChanged, this, [this] {
        emit scrollMetricsChanged();
        scheduleSnapshot();
    });
    ObjectContext::connect(&d->edgeAutoScroller, &EdgeAutoScroller::frame, this,
                           [this](const double dtMs) {
                               if (d->externalDragActive)
                                   onExternalDropScrollFrame(dtMs);
                               else
                                   onDragAutoScrollFrame(dtMs);
                           });

    applyTheme();
    ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                           &TrackCanvasItem::applyTheme);
    ObjectContext::connect(appModel, &AppModel::modelChanged, this, [this] {
        rebuildModelConnections();
        d->viewport.setVerticalContent(appModel->tracks().size() + 1, trackHeight);
        scheduleSnapshot();
    });
    ObjectContext::connect(appModel, &AppModel::trackChanged, this, [this] {
        rebuildModelConnections();
        d->viewport.setVerticalContent(appModel->tracks().size() + 1, trackHeight);
        scheduleSnapshot();
    });
    ObjectContext::connect(appModel, &AppModel::trackMoved, this, [this] {
        rebuildModelConnections();
        scheduleSnapshot();
    });
    ObjectContext::connect(appModel, &AppModel::timelineChanged, this, [this] {
        d->clips.invalidateTimeline();
        updateAutoPageTurnAvailability();
        scheduleSnapshot();
    });
    connect(appStatus, &AppStatus::selectedTrackIndexChanged, this,
            &TrackCanvasItem::scheduleSnapshot);
    connect(appStatus, &AppStatus::clipSelectionChanged, this, &TrackCanvasItem::scheduleSnapshot);
    // Anything outside the canvas can replace or clear the selection (delete, cut, undo, select
    // all), so the range anchor follows the platform selection instead of remembering a clip that
    // is gone.
    connect(appStatus, &AppStatus::clipSelectionChanged, this,
            [this](const QList<int> &selected) { d->gesture.synchronize(selected); });
    connect(appStatus, &AppStatus::activeClipIdChanged, this, &TrackCanvasItem::scheduleSnapshot);
    connect(appStatus, &AppStatus::pianoRollVisibleRectChanged, this, [this] {
        if (d->pianoRollPreview)
            requestSceneOverlay();
    });
    connect(appStatus, &AppStatus::pianoRollNoteEditPreviewChanged, this,
            &TrackCanvasItem::scheduleSnapshot);
    connect(appStatus, &AppStatus::pianoRollNoteErasePreviewChanged, this,
            &TrackCanvasItem::scheduleSnapshot);
    connect(appStatus, &AppStatus::projectEditableLengthChanged, this,
            &TrackCanvasItem::setSceneLength);
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, this,
                           [this](const AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::DeveloperOptions ||
                                   option == AppOptionsGlobal::All) {
                                   scheduleSnapshot();
                               }
                               if (option == AppOptionsGlobal::Appearance ||
                                   option == AppOptionsGlobal::All) {
                                   d->autoPageTurnAnimator.setMode(
                                       appOptions->appearance()->autoPageTurnAnimation);
                                   d->autoPageTurnAnimator.setRatioPercent(
                                       appOptions->appearance()->autoPageTurnRatioPercent);
                               }
                           });
    // Load-state edges can occur without a change to the clip.
    ObjectContext::connect(audioDecodingController, &AudioDecodingController::loadStateChanged,
                           this, &TrackCanvasItem::scheduleSnapshot);
    rebuildModelConnections();
    d->hintTicker.setInterval(16);
    connect(&d->hintTicker, &QTimer::timeout, this, &TrackCanvasItem::scheduleSnapshot);
    watchWindow(window());
    createScrollBars().bind(*this);
    QTimer::singleShot(0, this, [this] {
        const SingletonRegistry::Scope scope(d->context);
        emit scrollMetricsChanged();
        updateAutoPageTurnAvailability();
    });
}

TrackCanvasItem::~TrackCanvasItem() {
    const SingletonRegistry::Scope scope(d->context);
    d->gesture.finishDragSession(EditSessionEndReason::Discard);
}

TrackPanelViewState TrackCanvasItem::viewState() const {
    const auto state = d->viewport.state();
    if (d->pendingCenter) {
        return {d->pendingCenter->x(), d->pendingCenter->y(), state.horizontalScale,
                state.verticalScale};
    }
    return {state.centerTick, state.centerUnit - 0.5, state.horizontalScale, state.verticalScale};
}

bool TrackCanvasItem::centerAt(const double tick, const double trackIndex) {
    if (!std::isfinite(tick) || !std::isfinite(trackIndex))
        return false;
    d->wheelController->stop();
    // Document state can arrive before the workspace slot has been laid out.
    if (d->viewport.viewportSize().isEmpty()) {
        d->pendingCenter = QPointF(tick, trackIndex);
        return true;
    }
    return d->viewport.centerAt(tick, trackIndex + 0.5);
}

bool TrackCanvasItem::setViewScale(const double horizontalScale, const double verticalScale) {
    if (!std::isfinite(horizontalScale) || !std::isfinite(verticalScale) ||
        horizontalScale <= 0.0 || verticalScale <= 0.0) {
        return false;
    }
    d->wheelController->stop();
    const auto state = viewState();
    if (!d->viewport.setScale(horizontalScale, verticalScale,
                              QPointF(width() * 0.5, height() * 0.5))) {
        return false;
    }
    return d->viewport.viewportSize().isEmpty() ||
           centerAt(state.centerTick, state.centerTrackIndex);
}

HistoryFocusVisibility TrackCanvasItem::focusVisibility(const HistoryFocus &focus) const {
    if (!focus.isValid() || focus.kind != HistoryFocusKind::TrackClips)
        return HistoryFocusVisibility::Unavailable;
    QRectF focusRect;
    for (const auto id : focus.objectIds) {
        int trackIndex = -1;
        if (const auto *clip = appModel->findClipById(id, trackIndex)) {
            const auto left = d->viewport.tickToSceneX(clip->start() + clip->clipStart());
            const auto right =
                d->viewport.tickToSceneX(clip->start() + clip->clipStart() + clip->clipLen());
            const QRectF rect(left, d->viewport.unitToSceneY(trackIndex),
                              std::max(1.0, right - left), trackHeight * scaleY());
            focusRect = focusRect.isNull() ? rect : focusRect.united(rect);
        }
    }
    int trackIndex = focus.trackIndex;
    if (focus.trackId >= 0)
        appModel->findTrackById(focus.trackId, trackIndex);
    if (focusRect.isNull() && trackIndex >= 0 && trackIndex < appModel->tracks().size()) {
        focusRect =
            QRectF(d->viewport.tickToSceneX(focus.tickStart), d->viewport.unitToSceneY(trackIndex),
                   std::max(1.0, d->viewport.tickToSceneX(focus.tickEnd) -
                                     d->viewport.tickToSceneX(focus.tickStart)),
                   trackHeight * scaleY());
    }
    if (focusRect.isNull())
        return HistoryFocusVisibility::ContextSwitchRequired;
    return d->viewport.logicalVisibleSceneRect().contains(focusRect)
               ? HistoryFocusVisibility::Visible
               : HistoryFocusVisibility::ScrollRequired;
}

bool TrackCanvasItem::revealFocus(const HistoryFocus &focus, const bool animated) {
    if (!focus.isValid() || focus.kind != HistoryFocusKind::TrackClips)
        return false;
    d->wheelController->stop();
    const auto focusBounds = [this, &focus] {
        QRectF bounds;
        for (const auto id : focus.objectIds) {
            int trackIndex = -1;
            if (const auto *clip = appModel->findClipById(id, trackIndex)) {
                const auto left = d->viewport.tickToSceneX(clip->start() + clip->clipStart());
                const auto right =
                    d->viewport.tickToSceneX(clip->start() + clip->clipStart() + clip->clipLen());
                const QRectF rect(left, d->viewport.unitToSceneY(trackIndex),
                                  std::max(1.0, right - left), trackHeight * scaleY());
                bounds = bounds.isNull() ? rect : bounds.united(rect);
            }
        }
        if (!bounds.isNull())
            return bounds;
        int trackIndex = focus.trackIndex;
        if (focus.trackId >= 0)
            appModel->findTrackById(focus.trackId, trackIndex);
        if (trackIndex < 0)
            trackIndex = qRound((focus.valueStart + focus.valueEnd) * 0.5);
        if (trackIndex < 0)
            return QRectF();
        const auto left = d->viewport.tickToSceneX(focus.tickStart);
        const auto right = d->viewport.tickToSceneX(focus.tickEnd);
        return QRectF(left, d->viewport.unitToSceneY(trackIndex), std::max(1.0, right - left),
                      trackHeight * scaleY());
    };

    auto bounds = focusBounds();
    if (!bounds.isValid() || bounds.isNull())
        return false;
    constexpr double margin = 24.0;
    const auto viewportSize = d->viewport.viewportSize();
    const auto availableWidth = std::max(1.0, viewportSize.width() - margin * 2.0);
    const auto availableHeight = std::max(1.0, viewportSize.height() - margin * 2.0);
    auto targetScaleX = scaleX();
    auto targetScaleY = scaleY();
    if (bounds.width() > availableWidth)
        targetScaleX *= availableWidth / bounds.width();
    if (bounds.height() > availableHeight)
        targetScaleY *= availableHeight / bounds.height();
    targetScaleX = d->viewport.boundedScale(Qt::Horizontal, targetScaleX);
    targetScaleY = d->viewport.boundedScale(Qt::Vertical, targetScaleY);
    if (!d->viewport.setScale(targetScaleX, targetScaleY,
                              QPointF(viewportSize.width() * 0.5, viewportSize.height() * 0.5))) {
        return false;
    }
    bounds = focusBounds();
    if (!d->viewport.ensureVisible(bounds, margin, margin, animated))
        return false;
    return d->viewport.logicalVisibleSceneRect().contains(bounds);
}

QRectF TrackCanvasItem::logicalVisibleRect() const {
    return d->viewport.logicalVisibleSceneRect();
}

double TrackCanvasItem::scaleX() const {
    return d->viewport.horizontalScale();
}

double TrackCanvasItem::scaleY() const {
    return d->viewport.verticalScale();
}

double TrackCanvasItem::startTick() const {
    return d->viewport.startTick();
}

double TrackCanvasItem::endTick() const {
    return d->viewport.endTick();
}

void TrackCanvasItem::setSceneLength(const int tick) {
    d->baseSceneLength = std::max(0, tick);
    d->viewport.setContentTickRange(0.0, effectiveSceneLength());
    updateAutoPageTurnAvailability();
}

int TrackCanvasItem::effectiveSceneLength() const {
    return d->baseSceneLength + d->sceneLengthExtension;
}

void TrackCanvasItem::setSceneLengthExtension(const int ticks) {
    const auto extension = std::max(0, ticks);
    if (d->sceneLengthExtension == extension)
        return;
    d->sceneLengthExtension = extension;
    d->viewport.setContentTickRange(0.0, effectiveSceneLength());
}

void TrackCanvasItem::setLeftMarginPx(const double px) {
    d->clips.setLeftMargin(px);
    d->viewport.setLeftMarginPx(px);
}

void TrackCanvasItem::setPlaybackPosition(const double tick) {
    d->playbackPosition = tick;
    handleAutoPageTurn();
    requestFrame();
}

void TrackCanvasItem::setLastPlaybackPosition(const double tick) {
    d->lastPlaybackPosition = tick;
    scheduleSnapshot();
}

void TrackCanvasItem::onWheelHorScale(QWheelEvent *event) {
    d->wheelController->horizontalScale(event);
}

void TrackCanvasItem::onWheelVerScale(QWheelEvent *event) {
    d->wheelController->verticalScale(event);
}

void TrackCanvasItem::onWheelHorScroll(QWheelEvent *event) {
    d->wheelController->horizontalScroll(event);
}

void TrackCanvasItem::onWheelVerScroll(QWheelEvent *event) {
    d->wheelController->verticalScroll(event);
}

void TrackCanvasItem::setVerticalOffset(const double value) {
    d->wheelController->stop();
    d->viewport.setOffset({d->viewport.boundedOffset().x(), value});
}

void TrackCanvasItem::followListPan(double value) {
    d->wheelController->stop();
    d->viewport.followVerticalPan(value);
}

QSizeF TrackCanvasItem::scrollContentSize() const {
    const SingletonRegistry::Scope scope(d->context);
    return {d->viewport.tickToSceneX(effectiveSceneLength()),
            d->viewport.unitToSceneY(appModel->tracks().size() + 1)};
}

QPointF TrackCanvasItem::scrollOffset() const {
    return d->viewport.offset();
}

QSizeF TrackCanvasItem::scrollSteps() const {
    return {qreal(std::max(1, qFloor(width() / 10.0))),
            qreal(std::max(1, qRound(trackHeight * d->viewport.verticalScale())))};
}

void TrackCanvasItem::setScrollOffset(const QPointF &offset) {
    d->wheelController->stop();
    d->viewport.setOffset(offset);
}

bool TrackCanvasItem::inlineEditorContains(const QPointF &position) const {
    return d->titleEditor && d->titleEditor->containsViewportPoint(position);
}

void TrackCanvasItem::applyTheme() {
    auto *theme = ThemeManager::instance();
    theme->applyColor(d->backgroundColor, ThemeToken::EditorCanvasAlternate);
    theme->applyColor(d->barLineColor, ThemeToken::EditorGridBar);
    theme->applyColor(d->beatLineColor, ThemeToken::EditorGridBeat);
    theme->applyColor(d->commonLineColor, ThemeToken::EditorGridSubdivision);
    theme->applyColor(d->playPosIndicatorColor, ThemeToken::EditorPlayhead);
    theme->applyColor(d->lastPlayPosIndicatorColor, ThemeToken::EditorLastPlayhead);
    theme->applyColor(d->selectedTrackColor, ThemeToken::SurfaceRaised);
    theme->applyColor(d->clipSelectedBorderColor, ThemeToken::EditorSelectedBorder);
    theme->applyColor(d->clipHandleFillColor, ThemeToken::EditorClipHandleFill);
    theme->applyColor(d->clipHandleBorderColor, ThemeToken::EditorClipHandleBorder);
    theme->applyColor(d->clipHandleGripColor, ThemeToken::EditorClipHandleGrip);
    theme->applyColor(d->rubberBandBorderColor, ThemeToken::EditorSelectionBorder);
    theme->applyColor(d->rubberBandFillColor, ThemeToken::EditorSelectionFill);
    theme->applyColor(d->dropHighlightColor, ThemeToken::SelectionHoverFill);
    theme->applyColor(d->dropIndicatorColor, ThemeToken::EditorPlayhead);
    scheduleSnapshot();
}

void TrackCanvasItem::scheduleSnapshot() {
    requestSnapshot();
}

void TrackCanvasItem::geometryChange(const QRectF &next, const QRectF &previous) {
    EditorCanvasItem::geometryChange(next, previous);
    if (next.size() != previous.size() && d->penController) {
        d->viewport.setViewportSize(next.size());
        if (d->pendingCenter && !d->viewport.viewportSize().isEmpty()) {
            const auto target = *d->pendingCenter;
            d->pendingCenter.reset();
            centerAt(target.x(), target.y());
        }
        emit sizeChanged(next.size().toSize());
    }
}

bool TrackCanvasItem::routePointerInput(QEvent *event) {
    if (!d->penController)
        return false;
    const SingletonRegistry::Scope scope(d->context);
    if (d->penController->handleEvent(event) || d->touchController->handleEvent(event) ||
        d->wheelController->handleTouchpadEvent(event))
        return true;
    if (event->type() == QEvent::NativeGesture &&
        d->wheelController->handleNativeGesture(static_cast<QNativeGestureEvent *>(event))) {
        event->accept();
        return true;
    }
    return false;
}

bool TrackCanvasItem::event(QEvent *event) {
    if (!d->penController)
        return EditorCanvasItem::event(event);
    const SingletonRegistry::Scope scope(d->context);
    if (routePointerInput(event))
        return true;
    if (event->type() == QEvent::WindowDeactivate)
        interruptNavigation();
    if (event->type() == QEvent::ContextMenu)
        return showContextMenu(static_cast<QContextMenuEvent *>(event));
    return EditorCanvasItem::event(event);
}

void TrackCanvasItem::interruptNavigation() {
    const SingletonRegistry::Scope scope(d->context);
    d->touchController->cancel();
    d->penController->interrupt();
    d->wheelController->cancelGesture();
    d->viewport.stopAnimation();
    if (d->gesture.active())
        cancelTouchPointerInteraction();
    else
        disarmDragAutoScroll();
    if (d->externalDragActive)
        endExternalDropOverlay();
}

void TrackCanvasItem::watchWindow(QQuickWindow *quick) {
    disconnect(d->visibility);
    disconnect(d->active);
    if (d->watched)
        d->watched->removeEventFilter(this);
    d->watched = quick;
    if (!quick)
        return;
    quick->installEventFilter(this);
    if (auto *display = quickItemWindow(this)) {
        d->visibility = connect(display, &QWindow::visibleChanged, this, [this](bool visible) {
            if (!visible) {
                interruptNavigation();
                d->hintTicker.stop();
            } else {
                scheduleSnapshot();
            }
        });
        d->active = connect(display, &QWindow::activeChanged, this, [this, display] {
            if (!display->isActive())
                interruptNavigation();
        });
    }
}

bool TrackCanvasItem::eventFilter(QObject *watched, QEvent *event) {
    if (watched == d->watched && d->penController) {
        if (event->type() == QEvent::ApplicationFontChange)
            setCanvasFont(QGuiApplication::font());
        if (event->type() == QEvent::LanguageChange)
            scheduleSnapshot();
        if (handleScrollBarEvent(event) || d->penController->handleWindowTablet(*this, event))
            return true;
    }
    return EditorCanvasItem::eventFilter(watched, event);
}

void TrackCanvasItem::setPresentationEnabled(bool enabled) {
    const SingletonRegistry::Scope scope(d->context);
    d->presentationEnabled = enabled;
    if (enabled) {
        watchWindow(window());
        scheduleSnapshot();
    } else {
        interruptNavigation();
        d->hintTicker.stop();
    }
    updateAutoPageTurnAvailability();
}

void TrackCanvasItem::itemChange(ItemChange change, const ItemChangeData &data) {
    EditorCanvasItem::itemChange(change, data);
    if (!d->penController)
        return;
    if (change == ItemSceneChange) {
        interruptNavigation();
        watchWindow(data.window);
    } else if (change == ItemVisibleHasChanged) {
        if (data.boolValue) {
            scheduleSnapshot();
        } else {
            interruptNavigation();
            d->hintTicker.stop();
        }
    } else if (change == ItemDevicePixelRatioHasChanged) {
        d->glyphAtlas.clear();
        scheduleSnapshot();
    } else if (change == ItemTransformHasChanged) {
        scheduleSnapshot();
    }
}

void TrackCanvasItem::updatePolish() {
    const SingletonRegistry::Scope scope(d->context);
    EditorCanvasItem::updatePolish();
}

void TrackCanvasItem::wheelEvent(QWheelEvent *event) {
    if (!d->wheelController->handleWheel(event))
        EditorCanvasItem::wheelEvent(event);
}

void TrackCanvasItem::mousePressEvent(QMouseEvent *event) {
    d->lastPointerPosition = event->position();
    d->wheelController->stop();
    forceActiveFocus(Qt::MouseFocusReason);
    d->viewport.stopAnimation();
    disarmDragAutoScroll();
    const auto hit = d->clips.hitTest(event->position(), deviceScale());
    if (event->button() != Qt::LeftButton) {
        if (hit) {
            // A right press only decides what the menu acts on: plain semantics, so a group that
            // already contains the clip survives and the menu can edit all of it.
            d->gesture.updateClipSelection(*hit, Qt::NoModifier);
            scheduleSnapshot();
        } else {
            d->gesture.clearSelection();
        }
        EditorCanvasItem::mousePressEvent(event);
        return;
    }
    if (hit) {
        if (d->gesture.updateClipSelection(*hit, event->modifiers()))
            d->gesture.beginClipDrag(*hit, event, deviceScale());
    } else {
        d->gesture.beginRubberBand(event->position());
    }
    prepareDragAutoScroll(event->position());
    scheduleSnapshot();
    event->accept();
}

void TrackCanvasItem::mouseMoveEvent(QMouseEvent *event) {
    d->lastPointerPosition = event->position();
    if (d->gesture.active()) {
        d->gesture.update(event->position(), event->modifiers());
    } else {
        if (d->clipHandlesShown != d->clips.clipHandlesVisible(deviceScale()))
            scheduleSnapshot();
        updateCursor(event->position());
    }
    updateDragAutoScrollState(event->position());
    event->accept();
}

void TrackCanvasItem::mouseReleaseEvent(QMouseEvent *event) {
    d->lastPointerPosition = event->position();
    if (event->button() == Qt::LeftButton) {
        d->gesture.release();
        disarmDragAutoScroll();
        setSceneLengthExtension(0);
        scheduleSnapshot();
    }
    event->accept();
}

void TrackCanvasItem::stopTouchViewportAnimation() {
    d->wheelController->stop();
    d->viewport.stopAnimation();
}

Qt::Orientations TrackCanvasItem::panTouchViewportBy(QPointF deltaPixels, Qt::ScrollPhase phase) {
    return d->viewport.panBy(-deltaPixels, phase);
}

void TrackCanvasItem::zoomTouchViewportBy(const double horizontalFactor,
                                          const double verticalFactor, const QPointF &anchor) {
    const auto horizontal =
        d->viewport.boundedScale(Qt::Horizontal, d->viewport.horizontalScale() * horizontalFactor);
    const auto vertical =
        d->viewport.boundedScale(Qt::Vertical, d->viewport.verticalScale() * verticalFactor);
    d->viewport.setScale(horizontal, vertical, anchor);
}

EditorTouchTarget::ContentHit
    TrackCanvasItem::touchContentAt(const QPointF &viewportPosition) const {
    const auto dpr = deviceScale();
    // A new contact owns the selected clip's visible handles even when a precise
    // pointer cleared them between touches.
    if (const auto framed = d->clips.framedClip(dpr, true)) {
        const auto model =
            ClipHandleGeometry::viewportModelRect(framed->modelPhysicalRect, d->viewport.offset(),
                                                  dpr);
        if (ClipHandleGeometry::sideBandContains(model, viewportPosition))
            return ContentHit::Selected;
    }
    const auto hit = d->clips.hitTest(viewportPosition, deviceScale());
    if (!hit)
        return ContentHit::None;
    // A finger has to select a clip before it can move or resize it, so that
    // dragging across the arrangement scrolls instead of shuffling clips.
    return hit->selected ? ContentHit::Selected : ContentHit::Unselected;
}

EditorTouchTarget::BlankDragAction TrackCanvasItem::touchBlankDragAction() const {
    // Empty canvas in the arrangement view carries nothing to create, so a
    // plain finger drag there scrolls. Rubber band selection stays reachable
    // through a long press.
    return BlankDragAction::Pan;
}

EditorPenEraser TrackCanvasItem::penEraserAction() const {
    return EditorPenPolicy::arrangement();
}

void TrackCanvasItem::cancelTouchPointerInteraction() {
    d->gesture.cancel();
    disarmDragAutoScroll();
    setSceneLengthExtension(0);
    scheduleSnapshot();
}

bool TrackCanvasItem::touchRelayTextBegin(const QPointF &viewportPosition) {
    return d->titleEditor && d->titleEditor->relayTouchBegin(viewportPosition);
}

void TrackCanvasItem::touchRelayTextMove(const QPointF &viewportPosition) {
    if (d->titleEditor)
        d->titleEditor->relayTouchMove(viewportPosition);
}

void TrackCanvasItem::touchRelayTextEnd(const QPointF &viewportPosition) {
    if (d->titleEditor)
        d->titleEditor->relayTouchEnd(viewportPosition);
}

void TrackCanvasItem::touchRelayTextCancel() {
    if (d->titleEditor)
        d->titleEditor->relayTouchCancel();
}

void TrackCanvasItem::prepareDragAutoScroll(const QPointF &pressPosition) {
    d->edgeAutoScroller.prepareDrag(pressPosition);
}

void TrackCanvasItem::disarmDragAutoScroll() {
    d->edgeAutoScroller.stopDrag();
}

void TrackCanvasItem::updateDragAutoScrollState(const QPointF &pointerPosition) {
    const auto axes = d->gesture.autoScrollAxes();
    if (!axes) {
        disarmDragAutoScroll();
        return;
    }

    const QRectF viewportRect(QPointF(), size());
    d->edgeAutoScroller.setDragAxes(axes);
    d->edgeAutoScroller.updateDragState(pointerPosition, viewportRect,
                                        QGuiApplication::styleHints()->startDragDistance());
}

void TrackCanvasItem::onDragAutoScrollFrame(const double dtMs) {
    if (!d->edgeAutoScroller.isDragArmed() || !EditorPointer::isPointerPressed() || !isVisible()) {
        disarmDragAutoScroll();
        return;
    }

    const auto pointerPosition = d->lastPointerPosition;
    const QRectF viewportRect(QPointF(), size());
    const auto step = d->edgeAutoScroller.computeDragStep(pointerPosition, viewportRect, dtMs);
    if (step.x() > 0 && d->gesture.extendsScene()) {
        const auto maximumOffset =
            std::max(0.0, d->viewport.tickToSceneX(effectiveSceneLength()) - width());
        if (d->viewport.horizontalOffset() >= maximumOffset - 1.0) {
            const auto visibleTicks = std::max(1, qRound(endTick() - startTick()));
            setSceneLengthExtension(d->sceneLengthExtension + visibleTicks);
        }
    }
    if (!step.isNull())
        d->viewport.scrollBy(step);

    const auto clamped = EdgeAutoScroller::clampToRect(pointerPosition, viewportRect);
    d->gesture.continueAfterScroll(clamped);
    updateDragAutoScrollState(pointerPosition);
}

void TrackCanvasItem::mouseDoubleClickEvent(QMouseEvent *event) {
    if (const auto hit = d->clips.hitTest(event->position(), deviceScale())) {
        // The title band renames the clip in place, the body keeps opening it
        // in the clip editor.
        if (event->button() == Qt::LeftButton && !hit->pastePreview &&
            d->clips.titleBandViewportRect(*hit, deviceScale()).contains(event->position())) {
            beginClipTitleEdit(*hit);
            event->accept();
            return;
        }
        trackController->setActiveClip(hit->id);
        editorViewController->showBottomPanelPage(QStringLiteral("ClipEditor"));
        // The editor may live in a detached window that is minimized or behind
        // the arrangement. Opening a clip should reveal and focus that window.
        editorViewController->bringPanelWindowToFront(AppGlobal::ClipEditor);
        double targetTick = playbackController->position();
        double targetKey = 60.0;
        if (const auto key = d->clips.previewKeyAt(*hit, event->position(), deviceScale())) {
            targetTick = tickAt(event->position());
            targetKey = *key;
        }
        editorViewController->centerPianoRollAt(targetTick, targetKey);
    } else {
        // The virtual append row is an add-track affordance of its own: a
        // double click there appends a track instead of creating a clip.
        if (d->gesture.dragRowAt(event->position()) == appModel->tracks().size()) {
            trackController->onNewTrack();
            event->accept();
            return;
        }
        const auto trackIndex = trackIndexAt(event->position());
        if (trackIndex >= 0) {
            const auto tick = tickAt(event->position());
            trackController->onNewSingingClip(
                trackIndex,
                TimelineSnapUtils::snapDown(tick, snapStep(tick), appModel->timeline()));
        }
    }
    event->accept();
}

bool TrackCanvasItem::showContextMenu(QContextMenuEvent *event) {
    const auto position = mapFromScene(event->pos());
    TrackEditorMenuContext context;
    context.globalPos = event->globalPos();
    context.rawTick = tickAt(position);
    context.snappedTick = TimelineSnapUtils::snapDown(context.rawTick, snapStep(context.rawTick),
                                                      appModel->timeline());
    if (const auto hit = d->clips.hitTest(position, deviceScale())) {
        d->gesture.updateClipSelection(*hit, Qt::NoModifier);
        context.trackIndex = hit->trackIndex;
        context.clipId = hit->id;
        context.selectedClipIds = appStatus->selectedClips.get();
        context.target = hit->type == IClip::Audio ? TrackEditorMenuContext::Target::AudioClip
                                                   : TrackEditorMenuContext::Target::SingingClip;
        if (const auto *audio = qobject_cast<const AudioClip *>(appModel->findClipById(hit->id)))
            context.audioMissing = audio->pathStatus() == AudioClip::PathStatus::Missing;
    } else {
        context.trackIndex = trackIndexAt(position);
        if (context.trackIndex < 0) {
            event->ignore();
            return false;
        }
        d->gesture.clearSelection();
        scheduleSnapshot();
        context.target = TrackEditorMenuContext::Target::Background;
    }
    emit contextMenuRequested(context);
    event->accept();
    return true;
}

void TrackCanvasItem::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData()->hasUrls() &&
        !ExternalFileClassifier::classifyDrop(event->mimeData()->urls()).projectsOnly()) {
        d->wheelController->stop();
        event->acceptProposedAction();
        d->edgeAutoScroller.stopDrag();
        d->externalDragActive = true;
        d->dropScrollDistanceReached = false;
        d->dropDragStartPos = event->position();
        updateExternalDropOverlay(event->position());
        return;
    }
    EditorCanvasItem::dragEnterEvent(event);
}

void TrackCanvasItem::dragMoveEvent(QDragMoveEvent *event) {
    if (d->externalDragActive && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
        updateExternalDropOverlay(event->position());
        updateExternalDropScrollState(event->position());
        return;
    }
    EditorCanvasItem::dragMoveEvent(event);
}

void TrackCanvasItem::dragLeaveEvent(QDragLeaveEvent *event) {
    if (d->externalDragActive) {
        endExternalDropOverlay();
        event->accept();
        return;
    }
    EditorCanvasItem::dragLeaveEvent(event);
}

void TrackCanvasItem::dropEvent(QDropEvent *event) {
    if (d->externalDragActive && event->mimeData()->hasUrls()) {
        if (const auto slot = dropSlotAt(event->position()))
            emit externalDropRequested(*slot, event->mimeData()->urls());
        endExternalDropOverlay();
        event->acceptProposedAction();
        return;
    }
    EditorCanvasItem::dropEvent(event);
}

std::optional<TrackDropSlot> TrackCanvasItem::dropSlotAt(const QPointF &viewportPosition) const {
    const auto scenePos = d->viewport.viewportToScene(viewportPosition);
    if (scenePos.y() < 0)
        return std::nullopt;
    const auto unit = d->viewport.sceneYToUnit(scenePos.y());
    const auto trackIndex = static_cast<int>(std::floor(unit));
    TrackDropSlot slot;
    slot.snappedTick = snapTick(tickAt(viewportPosition));
    if (trackIndex >= 0 && trackIndex < appModel->tracks().size()) {
        slot.kind = TrackDropSlot::Kind::ExistingTrack;
        slot.trackIndex = trackIndex;
        return slot;
    }
    // The append row plus the empty area below it: a file dropped past the
    // last track always lands on the slot that creates a track.
    if (unit >= appModel->tracks().size()) {
        slot.kind = TrackDropSlot::Kind::Append;
        slot.trackIndex = appModel->tracks().size();
        return slot;
    }
    return std::nullopt;
}

void TrackCanvasItem::updateExternalDropOverlay(const QPointF &viewportPosition) {
    d->dropSlot = dropSlotAt(viewportPosition);
    scheduleSnapshot();
}

void TrackCanvasItem::endExternalDropOverlay() {
    d->externalDragActive = false;
    d->dropSlot.reset();
    d->dropScrollDistanceReached = false;
    d->edgeAutoScroller.stopDrag();
    scheduleSnapshot();
}

void TrackCanvasItem::updateExternalDropScrollState(const QPointF &viewportPosition) {
    if (!d->externalDragActive)
        return;
    if (!d->dropScrollDistanceReached) {
        if ((viewportPosition - d->dropDragStartPos).manhattanLength() <
            QGuiApplication::styleHints()->startDragDistance())
            return;
        d->dropScrollDistanceReached = true;
    }
    const QRectF viewportRect(QPointF(0, 0), size());
    const auto velocity = EdgeAutoScroller::velocity(viewportPosition, viewportRect, Qt::Vertical,
                                                     d->edgeAutoScroller.config());
    const bool inHotZone = !velocity.isNull();
    if (inHotZone && !d->edgeAutoScroller.isRunning())
        d->edgeAutoScroller.start();
    else if (!inHotZone && d->edgeAutoScroller.isRunning())
        d->edgeAutoScroller.stop();
}

void TrackCanvasItem::onExternalDropScrollFrame(const double dtMs) {
    // Safety net: stop if the drag ended without us seeing the event
    if (!d->externalDragActive || QGuiApplication::mouseButtons() == Qt::NoButton || !isVisible()) {
        d->edgeAutoScroller.stop();
        return;
    }
    const auto pointerPos = QPointF(mapFromGlobal(QCursor::pos()));
    const QRectF viewportRect(QPointF(0, 0), size());
    const auto step = d->edgeAutoScroller.computeStep(pointerPos, viewportRect, Qt::Vertical, dtMs);
    if (step.y() != 0)
        d->viewport.scrollBy({0.0, static_cast<double>(step.y())});
    const auto clamped = EdgeAutoScroller::clampToRect(pointerPos, viewportRect);
    updateExternalDropOverlay(clamped);
    // Stop the timer once the pointer left the hot zone (it may re-enter later)
    updateExternalDropScrollState(pointerPos);
}

void TrackCanvasItem::appendDropOverlay(EditorCanvasFrame &frame, const double dpr) const {
    if (!d->externalDragActive || !d->dropSlot)
        return;
    const auto slot = *d->dropSlot;
    const auto trackHeightPx = trackHeight * scaleY();
    const auto top = slot.trackIndex * trackHeightPx - d->viewport.verticalOffset();
    const auto right = width() * dpr;
    EditorGeometry::appendRect(frame.solidVertices,
                               QRectF(0, top * dpr, right, trackHeightPx * dpr),
                               d->dropHighlightColor);
    EditorGeometry::appendPixelAlignedHorizontalLine(frame.solidVertices, top * dpr, 0.0, right,
                                                     d->dropIndicatorColor);
    EditorGeometry::appendPixelAlignedHorizontalLine(
        frame.solidVertices, (top + trackHeightPx) * dpr, 0.0, right, d->dropIndicatorColor);
    const auto bottom =
        ((appModel->tracks().size() + 1) * trackHeightPx - d->viewport.verticalOffset()) * dpr;
    EditorGeometry::appendPixelAlignedVerticalLine(frame.solidVertices,
                                                   physicalViewportX(slot.snappedTick, dpr), 0.0,
                                                   bottom, d->dropIndicatorColor);
}

void TrackCanvasItem::appendSplitPreviewOverlay(EditorCanvasFrame &frame, const double dpr) const {
    if (!d->splitPreview)
        return;

    const auto rowHeight = trackHeight * scaleY();
    const auto top = d->splitPreview->trackIndex * rowHeight - d->viewport.verticalOffset();
    appendSplitIndicator(frame.solidVertices, physicalViewportX(d->splitPreview->splitTick, dpr),
                         top * dpr, (top + rowHeight) * dpr);
}

void TrackCanvasItem::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        cancelTouchPointerInteraction();
        event->accept();
        return;
    }
    const auto hasSelection = !appStatus->selectedClips.get().isEmpty();
    const auto step = event->modifiers() == Qt::AltModifier ? 1 : d->gesture.nudgeStep();
    if (hasSelection) {
        switch (event->key()) {
            case Qt::Key_Left:
            case Qt::Key_Right:
                d->gesture.nudgeSelection(event->key() == Qt::Key_Left ? -step : step, 0);
                event->accept();
                return;
            case Qt::Key_Up:
            case Qt::Key_Down:
                d->gesture.nudgeSelection(0, event->key() == Qt::Key_Up ? -1 : 1);
                event->accept();
                return;
            default:
                break;
        }
    }
    EditorCanvasItem::keyPressEvent(event);
}

void TrackCanvasItem::hoverMoveEvent(QHoverEvent *event) {
    // Scene updates can deliver mouse hover while a stationary finger owns an edge drag.
    if (!d->gesture.active() && !d->touchController->isGestureActive()) {
        // A precise pointer clears the touch affordance before the hover arrives.
        if (d->clipHandlesShown != d->clips.clipHandlesVisible(deviceScale()))
            scheduleSnapshot();
        updateCursor(event->position());
    }
    event->accept();
}

void TrackCanvasItem::hoverLeaveEvent(QHoverEvent *event) {
    unsetCursor();
    EditorCanvasItem::hoverLeaveEvent(event);
}

void TrackCanvasItem::mouseUngrabEvent() {
    if (d->gesture.active())
        cancelTouchPointerInteraction();
    EditorCanvasItem::mouseUngrabEvent();
}

void TrackCanvasItem::rebuildSnapshot(EditorCanvasFrame &frame) {
    const auto dpr = deviceScale();
    frame.solidVertices.clear();
    frame.drawList.clear();
    frame.clearColor = Qt::transparent;
    // Subtract the camera in double precision before packing viewport geometry into GPU floats.
    d->pixels = rasterCoordinates();
    frame.physicalCameraOffset = d->pixels.sceneGraphCamera;
    d->glyphAtlas.beginFrame();
    const QRectF canvas(QPointF(), size() * dpr);
    d->clipPaint.append(frame.solidVertices, canvas, d->pixels.rasterCamera,
                        canvas.adjusted(-1, -1, 1, 1),
                        {d->backgroundColor, {}, {}, 6.0 * dpr, 0.0, 0.0});
    appendGrid(frame, dpr);
    d->pianoRollPreview.reset();
    const TrackClipRenderer renderer{frame,
                                     d->glyphAtlas,
                                     d->clipPaint,
                                     d->viewport,
                                     *AppColorPalette::instance(),
                                     dpr,
                                     size() * dpr,
                                     d->pixels.rasterCamera,
                                     d->pixels.windowPixelOrigin,
                                     d->pianoRollPreview,
                                     d->clipMuteIcon,
                                     d->clipSelectedBorderColor,
                                     d->clipHandleFillColor,
                                     d->clipHandleBorderColor,
                                     d->clipHandleGripColor,
                                     canvasFont()};
    const bool loading = d->clips.append(renderer);
    d->clipHandlesShown = d->clips.clipHandlesVisible(dpr);
    const bool hintAnimated = loading && d->presentationEnabled && quickItemWindowVisible(this);
    if (hintAnimated && !d->hintTicker.isActive())
        d->hintTicker.start();
    else if (!hintAnimated && d->hintTicker.isActive())
        d->hintTicker.stop();
    appendPreviousPlayhead(frame.solidVertices, physicalViewportX(d->lastPlaybackPosition, dpr), {},
                           d->lastPlayPosIndicatorColor);
    appendDropOverlay(frame, dpr);
    appendSplitPreviewOverlay(frame, dpr);
    if (const auto selection = d->gesture.selectionRect()) {
        const auto rect =
            EditorItemGeometry::scaledRect(selection->translated(-d->viewport.offset()), dpr);
        d->clipPaint.append(frame.solidVertices, rect, d->pixels.rasterCamera,
                            QRectF(QPointF(), physicalViewportSize()).adjusted(-1, -1, 1, 1),
                            {d->rubberBandFillColor,
                             {},
                             d->rubberBandBorderColor,
                             EditorRoundedRect::selectionRadius * dpr,
                             0.0,
                             EditorRoundedRect::selectionWidth * dpr});
    }
    frame.drawList.finish(frame.solidVertices.size());
    d->glyphAtlas.populateTextureBatches(frame.textureBatches);
}

void TrackCanvasItem::rebuildModelConnections() {
    for (const auto *track : appModel->tracks()) {
        disconnect(track, nullptr, this, nullptr);
        ObjectContext::connect(track, &Track::propertyChanged, this,
                               &TrackCanvasItem::scheduleSnapshot);
        ObjectContext::connect(track, &Track::clipChanged, this,
                               [this](Track::ClipChangeType, Clip *) {
                                   rebuildModelConnections();
                                   scheduleSnapshot();
                               });
        for (const auto *clip : track->clips()) {
            disconnect(clip, nullptr, this, nullptr);
            ObjectContext::connect(clip, &Clip::propertyChanged, this, [this, clip] {
                d->clips.invalidateAudio(clip->id());
                // A property write moves or repaints the target, which ends an
                // open rename. The commit path has already closed the session,
                // so this only fires for changes coming from elsewhere.
                if (clip->id() == d->clips.editingTitle())
                    finishClipTitleEditing();
                scheduleSnapshot();
            });
            if (const auto *singing = qobject_cast<const SingingClip *>(clip)) {
                ObjectContext::connect(singing, &SingingClip::noteChanged, this,
                                       &TrackCanvasItem::scheduleSnapshot);
                ObjectContext::connect(singing, &SingingClip::voiceContextChanged, this,
                                       &TrackCanvasItem::scheduleSnapshot);
            }
            if (const auto *audio = qobject_cast<const AudioClip *>(clip)) {
                ObjectContext::connect(audio, &AudioClip::pathStatusChanged, this,
                                       &TrackCanvasItem::scheduleSnapshot);
            }
        }
    }
}

double TrackCanvasItem::physicalViewportX(const double tick, const double dpr) const {
    return (d->viewport.tickToSceneX(tick) - d->viewport.horizontalOffset()) * dpr;
}

void TrackCanvasItem::appendGrid(EditorCanvasFrame &frame, const double dpr) const {
    const auto physicalSize = physicalViewportSize();
    const auto right = physicalSize.width();
    if (appStatus->selectedTrackIndex >= 0) {
        const auto top =
            appStatus->selectedTrackIndex * trackHeight * scaleY() - d->viewport.verticalOffset();
        EditorGeometry::appendRect(frame.solidVertices,
                                   QRectF(0, top * dpr, right, trackHeight * scaleY() * dpr),
                                   d->selectedTrackColor);
    }
    TimelineLineEmitter emitter;
    // Full-width and full-height strokes cover the last client pixel even when
    // the viewport ends halfway through a device pixel.
    emitter.emitLines(
        appModel->timeline(), 128, d->viewport.startTick(), d->viewport.endTick(), width(),
        d->barLineColor, d->beatLineColor, d->commonLineColor,
        [this, &frame, dpr, bottom = physicalSize.height()](const int tick, const QColor &color) {
            EditorGeometry::appendAntialiasedVerticalLine(
                frame.solidVertices, physicalViewportX(tick, dpr), -dpr, bottom + dpr, dpr, color,
                d->pixels.rasterCamera.x());
        });
    for (int row = 1; row <= appModel->tracks().size(); ++row) {
        const auto y = (row * trackHeight * scaleY() - d->viewport.verticalOffset()) * dpr;
        EditorGeometry::appendAntialiasedHorizontalLine(frame.solidVertices, y, -dpr, right + dpr,
                                                        dpr, d->commonLineColor,
                                                        d->pixels.rasterCamera.y());
    }
}

void TrackCanvasItem::rebuildSceneOverlay(QVector<EditorSolidVertex> &vertices) {
    if (!d->pianoRollPreview)
        return;
    const auto &rect = appStatus->pianoRollVisibleRect.get();
    if (rect.isEmpty())
        return;
    const auto &clip = *d->pianoRollPreview;
    const auto start = std::max(rect.left() + clip.contentStartTick, double(clip.visibleStartTick));
    const auto end = std::min(rect.right() + clip.contentStartTick, double(clip.visibleEndTick));
    if (end <= start)
        return;

    const auto dpr = deviceScale();
    const auto &layout = clip.layout;
    const auto y = [&layout](double key) {
        return layout.contentTop + (layout.highestKeyIndex - key) * layout.noteHeight;
    };
    const QRectF overlay(QPointF(physicalViewportX(start, dpr), y(rect.bottom())),
                         QPointF(physicalViewportX(end, dpr), y(rect.top())));
    d->clipPaint.append(vertices, overlay, d->pixels.rasterCamera, clip.bounds,
                        {Qt::transparent,
                         {},
                         clip.border,
                         EditorItemGeometry::clipCornerRadius * dpr,
                         0.0,
                         EditorItemGeometry::clipBorderWidth * dpr});
}

void TrackCanvasItem::appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const {
    const auto dpr = deviceScale();
    EditorGeometry::appendAntialiasedVerticalOverlay(
        rects, physicalViewportX(d->playbackPosition, dpr) - d->pixels.rasterCamera.x(), 0.0,
        physicalViewportSize().height(), dpr, d->playPosIndicatorColor);
    const auto offset = d->pixels.rasterCamera.x() - d->pixels.sceneGraphCamera.x();
    for (auto &rect : rects)
        rect.physicalViewportRect.translate(offset, 0.0);
}

void TrackCanvasItem::showTrackPastePreview(const TrackPastePreviewData &data,
                                            const int previewTick, const int baseTrackIndex) {
    d->clips.setPastePreview(data, previewTick, baseTrackIndex);
    scheduleSnapshot();
}

void TrackCanvasItem::clearTrackPastePreview() {
    if (d->clips.clearPastePreview())
        scheduleSnapshot();
}

void TrackCanvasItem::showTrackSplitPreview(const TrackSplitPreviewData &data) {
    if (data.trackIndex < 0)
        return;
    if (d->splitPreview && d->splitPreview->trackIndex == data.trackIndex &&
        d->splitPreview->splitTick == data.splitTick)
        return;
    d->splitPreview = data;
    scheduleSnapshot();
}

void TrackCanvasItem::clearTrackSplitPreview() {
    if (!d->splitPreview)
        return;
    d->splitPreview.reset();
    scheduleSnapshot();
}

int TrackCanvasItem::trackIndexAt(const QPointF &viewportPosition) const {
    const auto unit = d->viewport.sceneYToUnit(d->viewport.viewportToScene(viewportPosition).y());
    const auto index = static_cast<int>(std::floor(unit));
    return index >= 0 && index < appModel->tracks().size() ? index : -1;
}

std::optional<TrackCanvasItem::ClipPresentation> TrackCanvasItem::clipPresentation(int id) const {
    const SingletonRegistry::Scope scope(d->context);
    return d->clips.presentation(id, deviceScale());
}

QList<TrackCanvasItem::ClipPresentation> TrackCanvasItem::pastePreviewPresentations() const {
    const SingletonRegistry::Scope scope(d->context);
    return d->clips.pastePresentations(deviceScale());
}

int TrackCanvasItem::clipIdAt(const QPointF &position) const {
    const SingletonRegistry::Scope scope(d->context);
    const auto clip = d->clips.hitTest(position, deviceScale());
    return clip ? clip->id : -1;
}

void TrackCanvasItem::beginClipTitleEdit(const TrackClipSnapshot &clip) {
    if (!d->titleEditor || clip.id < 0 || clip.pastePreview)
        return;
    const auto band = d->clips.titleBandViewportRect(clip, deviceScale());
    if (band.isEmpty())
        return;
    const auto *modelClip = appModel->findClipById(clip.id);
    if (!modelClip)
        return;
    // The snapshot reads the id, so marking it before the session opens keeps
    // the painted title off the frame that lands under the editor.
    d->clips.setEditingTitle(clip.id);
    scheduleSnapshot();
    // Remember the offset the band was anchored at, so a later viewport change
    // can tell a moved content from a mere host resize.
    d->titleEditOffset = d->viewport.offset();
    const QRect anchor(band.topLeft().toPoint(), band.bottomRight().toPoint());
    d->titleEditor->begin(clip.id, anchor, modelClip->name(), canvasFont());
}

void TrackCanvasItem::finishClipTitleEditing() {
    if (d->titleEditor)
        d->titleEditor->submit();
}

void TrackCanvasItem::cancelClipTitleEditing() {
    if (d->titleEditor)
        d->titleEditor->cancel();
}

int TrackCanvasItem::tickAt(const QPointF &viewportPosition) const {
    return qRound(d->viewport.sceneXToTick(d->viewport.viewportToScene(viewportPosition).x()));
}

int TrackCanvasItem::snapTick(const int tick) const {
    return TimelineSnapUtils::snapNearest(tick, snapStep(tick), appModel->timeline());
}

int TrackCanvasItem::snapStep(const int tick) const {
    TimelineLineEmitter emitter;
    const auto pixelsPerTick =
        scaleX() * TracksEditorGlobal::pixelsPerQuarterNote / AppGlobal::ticksPerQuarterNote;
    const auto ticksPerPixel = pixelsPerTick > 0.0 ? 1.0 / pixelsPerTick : 0.0;
    return emitter.gridStep(appModel->timeline(), 128, ticksPerPixel, tick);
}

void TrackCanvasItem::updateCursor(const QPointF &position) {
    const auto clip = d->clips.hitTest(position, deviceScale());
    if (!clip) {
        unsetCursor();
        return;
    }
    const auto physical = d->viewport.viewportToScene(position).x() * deviceScale();
    const auto relative = physical - clip->modelPhysicalRect.left();
    const auto tolerance = EditorPointer::resizeTolerance() * deviceScale();
    const auto edge =
        EditorResizeUtils::horizontalEdgeAt(relative, clip->modelPhysicalRect.width(), tolerance);
    setCursor(edge == EditorResizeUtils::HorizontalEdge::None ? Qt::ArrowCursor
                                                              : Qt::SizeHorCursor);
}

void TrackCanvasItem::setAutoPageTurn(const bool enabled) {
    d->autoTurnPage = enabled;
    if (enabled)
        handleAutoPageTurn(true);
}

void TrackCanvasItem::handleAutoPageTurn(const bool justEnabled) {
    const bool active =
        d->autoTurnPage && d->autoPageTurnAvailable && !d->edgeAutoScroller.isRunning() &&
        appStatus->currentEditObject == AppStatus::EditObjectType::None;
    d->autoPageTurnAnimator.setActive(active);
    if (!active)
        return;
    const bool userNavigating =
        (d->wheelController && d->wheelController->isHorizontalNavigationActive()) ||
        (d->touchController && d->touchController->isHorizontalNavigationActive()) ||
        isHorizontalScrollBarInteracting() || d->viewport.isOffsetAnimationRunning();
    const bool playbackAdvancing = playbackController->playbackStatus() == PlaybackGlobal::Playing &&
                                   !playbackController->isEngineBuffering();
    d->autoPageTurnAnimator.onPlaybackPosition(
        d->playbackPosition, playbackAdvancing, justEnabled, userNavigating);
}

void TrackCanvasItem::updateAutoPageTurnAvailability() {
    const bool available =
        AutoPageTurnUtils::isPageDurationAvailable(appModel->timeline(), startTick(), endTick());
    if (d->autoPageTurnAvailable != available) {
        d->autoPageTurnAvailable = available;
        emit autoPageTurnAvailabilityChanged(available);
    }
}
