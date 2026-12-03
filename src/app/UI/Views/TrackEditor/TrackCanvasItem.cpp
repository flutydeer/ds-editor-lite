#include "TrackCanvasItem.h"
#include "UI/Views/Common/EditorScrollBars.h"
#include <lite/Support/ObjectContext.h>

#include <lite/ProjectModel/Utils/ClipResizeUtils.h>
#include "SingingClipPreviewLayout.h"
#include "Controller/AudioDecodingController.h"
#include "Controller/EditorViewController.h"
#include "UI/Views/Common/EditorSelectionUtils.h"
#include "Utils/UiLanguageManager.h"
#include "Controller/PlaybackController.h"
#include "Controller/TrackController.h"
#include "Global/AppGlobal.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "Modules/Import/ExternalFileClassifier.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/WaveformRhiUtils.h"
#include "UI/Views/Common/TimelineLineEmitter.h"
#include "UI/Utils/SpeakerMixDisplayUtils.h"
#include "UI/Views/Common/AutoPageTurnUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorResizeUtils.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"
#include "UI/Views/Common/EditorWheelController.h"
#include "UI/Views/Common/AudioLoadHint.h"
#include "UI/Views/Common/ClipTitleInlineEdit.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/MusicBase/TimelineSnapUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFontMetricsF>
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
#include <numbers>

using namespace TracksEditorGlobal;

namespace {
    QString commonClipTitle(const Clip::ClipCommonProperties &properties, const int id,
                            const double scaleX, const double scaleY) {
        const auto showDebug = appOptions->developer()->showClipDebugInfo;
        const auto control = (showDebug ? QStringLiteral("id: %1 ").arg(id) : QString()) +
                             QStringLiteral("%1 %2dB %3 ")
                                 .arg(properties.name, QLocale().toString(properties.gain),
                                      properties.mute ? QStringLiteral("M") : QString());
        if (!showDebug)
            return control;
        return control + QStringLiteral("s: %1 l: %2 cs: %3 cl: %4 sx: %5 sy: %6")
                             .arg(properties.start)
                             .arg(properties.length)
                             .arg(properties.clipStart)
                             .arg(properties.clipLen)
                             .arg(scaleX)
                             .arg(scaleY);
    }

}

TrackCanvasItem::TrackCanvasItem(QQuickItem *parent, ThemeSource theme)
    : EditorCanvasItem(parent), m_context(SingletonRegistry::current()),
      m_applicationAppearance(theme == ThemeSource::ApplicationPalette), m_viewport(nullptr),
      m_glyphAtlas(QSize(1024, 1024), 4) {
    ObjectContext::bind(this);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setFlag(ItemAcceptsDrops);
    setActiveFocusOnTab(true);
    m_viewport.setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_viewport.setScaleBounds(0.0001, 10000.0, 0.575, 8.0);
    m_viewport.setEnsureContentFillsViewport(true, false);
    m_baseSceneLength = std::max(0, appStatus->projectEditableLength.get());
    m_viewport.setContentTickRange(0.0, effectiveSceneLength());
    // One extra unit for the virtual append slot at the bottom of the canvas
    m_viewport.setVerticalContent(appModel->tracks().size() + 1, trackHeight);
    m_wheelController = std::make_unique<EditorWheelController>(&m_viewport, this, this);
    m_touchController = new EditorTouchController(this, this);
    m_penController = new EditorPenController(this, this);
    // Ctrl pressed or released mid-gesture has to reach the preview even when
    // the canvas does not hold the keyboard focus. The watcher is enabled only
    // while a clip gesture owns the pointer, so the session guard is enough.
    m_modifierWatcher =
        new EditorModifierWatcher(this, [this](const Qt::KeyboardModifiers modifiers) {
            if (m_dragSession.active())
                updateDrag(m_lastPointerPosition, modifiers);
        });

    // Inline clip title rename. The session commits itself; the canvas only
    // keeps the snapshot's painted title in step with it.
    m_titleEditor = new ClipTitleInlineEdit(this);
    connect(m_titleEditor, &ClipTitleInlineEdit::sessionFinished, this, [this](const int clipId) {
        if (m_titleEditingClipId != clipId)
            return;
        m_titleEditingClipId = -1;
        scheduleSnapshot();
    });
    // Every external event that moves the target ends the session. Zoom always
    // does, because the band scales with the content. A plain host resize does
    // not: the viewport controller keeps the offset across one, and Windows
    // resizes the foreground window to make room for the touch keyboard, so
    // only an offset that actually moved may close the editor.
    connect(&m_viewport, &EditorViewportController::scaleChanged, this,
            &TrackCanvasItem::finishClipTitleEditing);
    connect(&m_viewport, &EditorViewportController::viewportChanged, this, [this] {
        if (m_titleEditor && m_titleEditor->isEditing() &&
            m_viewport.offset() != m_titleEditOffset) {
            finishClipTitleEditing();
        }
        m_titleEditOffset = m_viewport.offset();
    });

    connect(&m_viewport, &EditorViewportController::scaleChanged, this,
            &TrackCanvasItem::scaleChanged);
    connect(&m_viewport, &EditorViewportController::timeRangeChanged, this,
            &TrackCanvasItem::timeRangeChanged);
    connect(&m_viewport, &EditorViewportController::timeRangeChanged, this,
            &TrackCanvasItem::updateAutoPageTurnAvailability);
    connect(&m_viewport, &EditorViewportController::scrollChanged, this,
            [this](const double, const double vertical) {
                emit verticalOffsetChanged(vertical);
                emit visibleRectChanged(logicalVisibleRect());
            });
    connect(&m_viewport, &EditorViewportController::viewportChanged, this, [this] {
        emit scrollMetricsChanged();
        scheduleSnapshot();
    });
    ObjectContext::connect(&m_edgeAutoScroller, &EdgeAutoScroller::frame, this, [this](const double dtMs) {
        if (m_externalDragActive)
            onExternalDropScrollFrame(dtMs);
        else
            onDragAutoScrollFrame(dtMs);
    });

    if (m_applicationAppearance) {
        applyTheme();
        ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                               &TrackCanvasItem::applyTheme);
    } else {
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &TrackCanvasItem::scheduleSnapshot);
    }
    ObjectContext::connect(appModel, &AppModel::modelChanged, this, [this] {
        rebuildModelConnections();
        m_viewport.setVerticalContent(appModel->tracks().size() + 1, trackHeight);
        scheduleSnapshot();
    });
    ObjectContext::connect(appModel, &AppModel::trackChanged, this, [this] {
        rebuildModelConnections();
        m_viewport.setVerticalContent(appModel->tracks().size() + 1, trackHeight);
        scheduleSnapshot();
    });
    ObjectContext::connect(appModel, &AppModel::trackMoved, this, [this] {
        rebuildModelConnections();
        scheduleSnapshot();
    });
    ObjectContext::connect(appModel, &AppModel::timelineChanged, this, [this] {
        for (const auto &sampler : m_audioWaveformSamplers)
            sampler->invalidate();
        updateAutoPageTurnAvailability();
        scheduleSnapshot();
    });
    connect(appStatus, &AppStatus::selectedTrackIndexChanged, this,
            &TrackCanvasItem::scheduleSnapshot);
    connect(appStatus, &AppStatus::clipSelectionChanged, this, &TrackCanvasItem::scheduleSnapshot);
    // Anything outside the canvas can replace or clear the selection (delete, cut, undo, select all),
    // so the range anchor follows the platform selection instead of remembering a clip that is gone.
    connect(appStatus, &AppStatus::clipSelectionChanged, this,
            [this](const QList<int> &selected) { m_selectionModel.synchronize(selected); });
    connect(appStatus, &AppStatus::activeClipIdChanged, this, &TrackCanvasItem::scheduleSnapshot);
    connect(appStatus, &AppStatus::pianoRollVisibleRectChanged, this,
            &TrackCanvasItem::scheduleSnapshot);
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
                           });
    rebuildModelConnections();
    m_hintTicker.setInterval(16);
    connect(&m_hintTicker, &QTimer::timeout, this, &TrackCanvasItem::scheduleSnapshot);
    watchWindow(window());
    createScrollBars().bind(*this);
    QTimer::singleShot(0, this, [this] {
        const SingletonRegistry::Scope scope(m_context);
        emit scrollMetricsChanged();
        updateAutoPageTurnAvailability();
    });
}

TrackCanvasItem::~TrackCanvasItem() {
    const SingletonRegistry::Scope scope(m_context);
    finishDragSession(EditSessionEndReason::Discard);
}

TrackPanelViewState TrackCanvasItem::viewState() const {
    const auto state = m_viewport.state();
    if (m_pendingCenter) {
        return {m_pendingCenter->x(), m_pendingCenter->y(), state.horizontalScale,
                state.verticalScale};
    }
    return {state.centerTick, state.centerUnit - 0.5, state.horizontalScale, state.verticalScale};
}

bool TrackCanvasItem::centerAt(const double tick, const double trackIndex) {
    if (!std::isfinite(tick) || !std::isfinite(trackIndex))
        return false;
    m_wheelController->stop();
    // Document state can arrive before the workspace slot has been laid out.
    if (m_viewport.viewportSize().isEmpty()) {
        m_pendingCenter = QPointF(tick, trackIndex);
        return true;
    }
    return m_viewport.centerAt(tick, trackIndex + 0.5);
}

bool TrackCanvasItem::setViewScale(const double horizontalScale, const double verticalScale) {
    if (!std::isfinite(horizontalScale) || !std::isfinite(verticalScale) ||
        horizontalScale <= 0.0 || verticalScale <= 0.0) {
        return false;
    }
    m_wheelController->stop();
    const auto state = viewState();
    if (!m_viewport.setScale(horizontalScale, verticalScale,
                             QPointF(width() * 0.5, height() * 0.5))) {
        return false;
    }
    return m_viewport.viewportSize().isEmpty() || centerAt(state.centerTick, state.centerTrackIndex);
}

HistoryFocusVisibility TrackCanvasItem::focusVisibility(const HistoryFocus &focus) const {
    if (!focus.isValid() || focus.kind != HistoryFocusKind::TrackClips)
        return HistoryFocusVisibility::Unavailable;
    QRectF focusRect;
    for (const auto id : focus.objectIds) {
        int trackIndex = -1;
        if (const auto *clip = appModel->findClipById(id, trackIndex)) {
            const auto left = m_viewport.tickToSceneX(clip->start() + clip->clipStart());
            const auto right =
                m_viewport.tickToSceneX(clip->start() + clip->clipStart() + clip->clipLen());
            const QRectF rect(left, m_viewport.unitToSceneY(trackIndex),
                              std::max(1.0, right - left), trackHeight * scaleY());
            focusRect = focusRect.isNull() ? rect : focusRect.united(rect);
        }
    }
    int trackIndex = focus.trackIndex;
    if (focus.trackId >= 0)
        appModel->findTrackById(focus.trackId, trackIndex);
    if (focusRect.isNull() && trackIndex >= 0 && trackIndex < appModel->tracks().size()) {
        focusRect =
            QRectF(m_viewport.tickToSceneX(focus.tickStart), m_viewport.unitToSceneY(trackIndex),
                   std::max(1.0, m_viewport.tickToSceneX(focus.tickEnd) -
                                     m_viewport.tickToSceneX(focus.tickStart)),
                   trackHeight * scaleY());
    }
    if (focusRect.isNull())
        return HistoryFocusVisibility::ContextSwitchRequired;
    return m_viewport.logicalVisibleSceneRect().contains(focusRect)
               ? HistoryFocusVisibility::Visible
               : HistoryFocusVisibility::ScrollRequired;
}

bool TrackCanvasItem::revealFocus(const HistoryFocus &focus, const bool animated) {
    if (!focus.isValid() || focus.kind != HistoryFocusKind::TrackClips)
        return false;
    m_wheelController->stop();
    const auto focusBounds = [this, &focus] {
        QRectF bounds;
        for (const auto id : focus.objectIds) {
            int trackIndex = -1;
            if (const auto *clip = appModel->findClipById(id, trackIndex)) {
                const auto left = m_viewport.tickToSceneX(clip->start() + clip->clipStart());
                const auto right =
                    m_viewport.tickToSceneX(clip->start() + clip->clipStart() + clip->clipLen());
                const QRectF rect(left, m_viewport.unitToSceneY(trackIndex),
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
        const auto left = m_viewport.tickToSceneX(focus.tickStart);
        const auto right = m_viewport.tickToSceneX(focus.tickEnd);
        return QRectF(left, m_viewport.unitToSceneY(trackIndex), std::max(1.0, right - left),
                      trackHeight * scaleY());
    };

    auto bounds = focusBounds();
    if (!bounds.isValid() || bounds.isNull())
        return false;
    constexpr double margin = 24.0;
    const auto viewportSize = m_viewport.viewportSize();
    const auto availableWidth = std::max(1.0, viewportSize.width() - margin * 2.0);
    const auto availableHeight = std::max(1.0, viewportSize.height() - margin * 2.0);
    auto targetScaleX = scaleX();
    auto targetScaleY = scaleY();
    if (bounds.width() > availableWidth)
        targetScaleX *= availableWidth / bounds.width();
    if (bounds.height() > availableHeight)
        targetScaleY *= availableHeight / bounds.height();
    targetScaleX = m_viewport.boundedScale(Qt::Horizontal, targetScaleX);
    targetScaleY = m_viewport.boundedScale(Qt::Vertical, targetScaleY);
    if (!m_viewport.setScale(targetScaleX, targetScaleY,
                             QPointF(viewportSize.width() * 0.5, viewportSize.height() * 0.5))) {
        return false;
    }
    bounds = focusBounds();
    if (!m_viewport.ensureVisible(bounds, margin, margin, animated))
        return false;
    return m_viewport.logicalVisibleSceneRect().contains(bounds);
}

QRectF TrackCanvasItem::logicalVisibleRect() const {
    return m_viewport.logicalVisibleSceneRect();
}

double TrackCanvasItem::scaleX() const {
    return m_viewport.horizontalScale();
}

double TrackCanvasItem::scaleY() const {
    return m_viewport.verticalScale();
}

double TrackCanvasItem::startTick() const {
    return m_viewport.startTick();
}

double TrackCanvasItem::endTick() const {
    return m_viewport.endTick();
}

void TrackCanvasItem::setSceneLength(const int tick) {
    m_baseSceneLength = std::max(0, tick);
    m_viewport.setContentTickRange(0.0, effectiveSceneLength());
    updateAutoPageTurnAvailability();
}

int TrackCanvasItem::effectiveSceneLength() const {
    return m_baseSceneLength + m_sceneLengthExtension;
}

void TrackCanvasItem::setSceneLengthExtension(const int ticks) {
    const auto extension = std::max(0, ticks);
    if (m_sceneLengthExtension == extension)
        return;
    m_sceneLengthExtension = extension;
    m_viewport.setContentTickRange(0.0, effectiveSceneLength());
}

void TrackCanvasItem::setLeftMarginPx(const double px) {
    m_leftMarginPx = px;
    m_viewport.setLeftMarginPx(px);
}

void TrackCanvasItem::setPlaybackPosition(const double tick) {
    m_playbackPosition = tick;
    handleAutoPageTurn();
    requestFrame();
}

void TrackCanvasItem::setLastPlaybackPosition(const double tick) {
    m_lastPlaybackPosition = tick;
    scheduleSnapshot();
}

void TrackCanvasItem::onWheelHorScale(QWheelEvent *event) {
    m_wheelController->horizontalScale(event);
}

void TrackCanvasItem::onWheelVerScale(QWheelEvent *event) {
    m_wheelController->verticalScale(event);
}

void TrackCanvasItem::onWheelHorScroll(QWheelEvent *event) {
    m_wheelController->horizontalScroll(event);
}

void TrackCanvasItem::onWheelVerScroll(QWheelEvent *event) {
    m_wheelController->verticalScroll(event);
}

void TrackCanvasItem::setVerticalOffset(const double value) {
    m_wheelController->stop();
    m_viewport.scrollBy({0.0, value - m_viewport.verticalOffset()});
}

QSizeF TrackCanvasItem::scrollContentSize() const {
    const SingletonRegistry::Scope scope(m_context);
    return {m_viewport.tickToSceneX(effectiveSceneLength()),
            m_viewport.unitToSceneY(appModel->tracks().size() + 1)};
}

QPointF TrackCanvasItem::scrollOffset() const {
    return m_viewport.offset();
}

QSizeF TrackCanvasItem::scrollSteps() const {
    return {qreal(std::max(1, qFloor(width() / 10.0))),
            qreal(std::max(1, qRound(trackHeight * m_viewport.verticalScale())))};
}

void TrackCanvasItem::setScrollOffset(const QPointF &offset) {
    m_wheelController->stop();
    m_viewport.setOffset(offset);
}

bool TrackCanvasItem::inlineEditorContains(const QPointF &position) const {
    return m_titleEditor && m_titleEditor->containsViewportPoint(position);
}

void TrackCanvasItem::applyTheme() {
    auto *theme = ThemeManager::instance();
    const auto load = [theme](QColor &target, const QString &token) {
        const auto color = theme->semanticColor(token);
        if (color.isValid())
            target = color;
    };
    load(m_backgroundColor, QStringLiteral("editor.canvasAlternate"));
    load(m_barLineColor, QStringLiteral("editor.grid.bar"));
    load(m_beatLineColor, QStringLiteral("editor.grid.beat"));
    load(m_commonLineColor, QStringLiteral("editor.grid.subdivision"));
    load(m_playPosIndicatorColor, QStringLiteral("editor.playhead"));
    load(m_lastPlayPosIndicatorColor, QStringLiteral("editor.lastPlayhead"));
    load(m_selectedTrackColor, QStringLiteral("surface.raised"));
    load(m_clipSelectedBorderColor, QStringLiteral("editor.selectedBorder"));
    load(m_rubberBandBorderColor, QStringLiteral("editor.selection.border"));
    load(m_rubberBandFillColor, QStringLiteral("editor.selection.fill"));
    load(m_dropHighlightColor, QStringLiteral("selection.hoverFill"));
    load(m_dropIndicatorColor, QStringLiteral("editor.playhead"));
    scheduleSnapshot();
}

void TrackCanvasItem::scheduleSnapshot() {
    requestSnapshot();
}

void TrackCanvasItem::geometryChange(const QRectF &next, const QRectF &previous) {
    EditorCanvasItem::geometryChange(next, previous);
    if (next.size() != previous.size() && m_penController) {
        m_viewport.setViewportSize(next.size());
        if (m_pendingCenter && !m_viewport.viewportSize().isEmpty()) {
            const auto target = *m_pendingCenter;
            m_pendingCenter.reset();
            centerAt(target.x(), target.y());
        }
        emit sizeChanged(next.size().toSize());
    }
}

bool TrackCanvasItem::routePointerInput(QEvent *event) {
    if (!m_penController)
        return false;
    const SingletonRegistry::Scope scope(m_context);
    if (m_penController->handleEvent(event) || m_touchController->handleEvent(event) ||
        m_wheelController->handleTouchpadEvent(event))
        return true;
    if (event->type() == QEvent::NativeGesture &&
        m_wheelController->handleNativeGesture(static_cast<QNativeGestureEvent *>(event))) {
        event->accept();
        return true;
    }
    return false;
}

bool TrackCanvasItem::event(QEvent *event) {
    if (!m_penController)
        return EditorCanvasItem::event(event);
    const SingletonRegistry::Scope scope(m_context);
    if (routePointerInput(event))
        return true;
    if (event->type() == QEvent::WindowDeactivate)
        interruptNavigation();
    if (event->type() == QEvent::ContextMenu)
        return showContextMenu(static_cast<QContextMenuEvent *>(event));
    return EditorCanvasItem::event(event);
}

void TrackCanvasItem::interruptNavigation() {
    const SingletonRegistry::Scope scope(m_context);
    m_touchController->cancel();
    m_penController->interrupt();
    m_wheelController->cancelGesture();
    m_viewport.stopAnimation();
    if (m_dragMode != DragMode::None)
        discardDrag();
    else
        disarmDragAutoScroll();
    if (m_externalDragActive)
        endExternalDropOverlay();
}

void TrackCanvasItem::watchWindow(QQuickWindow *quick) {
    disconnect(m_visibility);
    disconnect(m_active);
    if (m_watched)
        m_watched->removeEventFilter(this);
    m_watched = quick;
    if (!quick)
        return;
    quick->installEventFilter(this);
    if (auto *display = EditorInputSurface(this).renderWindow()) {
        m_visibility = connect(display, &QWindow::visibleChanged, this, [this](bool visible) {
            if (!visible) {
                interruptNavigation();
                m_hintTicker.stop();
            } else {
                scheduleSnapshot();
            }
        });
        m_active = connect(display, &QWindow::activeChanged, this, [this, display] {
            if (!display->isActive())
                interruptNavigation();
        });
    }
}

bool TrackCanvasItem::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_watched && m_penController) {
        if (event->type() == QEvent::ApplicationFontChange && m_applicationAppearance)
            setCanvasFont(QGuiApplication::font());
        if (event->type() == QEvent::LanguageChange)
            scheduleSnapshot();
        if (handleScrollBarEvent(event) || m_penController->handleWindowTablet(*this, event))
            return true;
    }
    return EditorCanvasItem::eventFilter(watched, event);
}

void TrackCanvasItem::setPresentationEnabled(bool enabled) {
    const SingletonRegistry::Scope scope(m_context);
    m_presentationEnabled = enabled;
    if (enabled) {
        watchWindow(window());
        scheduleSnapshot();
    } else {
        interruptNavigation();
        m_hintTicker.stop();
    }
    updateAutoPageTurnAvailability();
}

void TrackCanvasItem::itemChange(ItemChange change, const ItemChangeData &data) {
    EditorCanvasItem::itemChange(change, data);
    if (!m_penController)
        return;
    if (change == ItemSceneChange) {
        interruptNavigation();
        watchWindow(data.window);
    } else if (change == ItemVisibleHasChanged) {
        if (data.boolValue) {
            scheduleSnapshot();
        } else {
            interruptNavigation();
            m_hintTicker.stop();
        }
    } else if (change == ItemDevicePixelRatioHasChanged) {
        m_glyphAtlas.clear();
        scheduleSnapshot();
    } else if (change == ItemTransformHasChanged) {
        scheduleSnapshot();
    }
}

void TrackCanvasItem::updatePolish() {
    const SingletonRegistry::Scope scope(m_context);
    EditorCanvasItem::updatePolish();
}

void TrackCanvasItem::wheelEvent(QWheelEvent *event) {
    if (!m_wheelController->handleWheel(event))
        EditorCanvasItem::wheelEvent(event);
}

void TrackCanvasItem::mousePressEvent(QMouseEvent *event) {
    m_lastPointerPosition = event->position();
    m_wheelController->stop();
    forceActiveFocus(Qt::MouseFocusReason);
    m_viewport.stopAnimation();
    disarmDragAutoScroll();
    const auto hit = hitTest(event->position());
    if (event->button() != Qt::LeftButton) {
        if (hit) {
            // A right press only decides what the menu acts on: plain semantics, so a group that
            // already contains the clip survives and the menu can edit all of it.
            updateClipSelection(*hit, Qt::NoModifier);
            scheduleSnapshot();
        } else {
            m_selectionModel.cancelPress();
            syncSelection({});
        }
        EditorCanvasItem::mousePressEvent(event);
        return;
    }
    if (hit) {
        if (updateClipSelection(*hit, event->modifiers()))
            beginClipDrag(*hit, event);
    } else {
        m_selectionModel.cancelPress();
        syncSelection({});
        m_dragMode = DragMode::RectSelect;
        m_rubberBandStart = m_viewport.viewportToScene(event->position());
        m_rubberBandEnd = m_rubberBandStart;
    }
    prepareDragAutoScroll(event->position());
    scheduleSnapshot();
    event->accept();
}

void TrackCanvasItem::mouseMoveEvent(QMouseEvent *event) {
    m_lastPointerPosition = event->position();
    if (m_dragMode == DragMode::RectSelect) {
        updateRubberBandSelection(event->position());
    } else if (m_dragMode != DragMode::None) {
        updateDrag(event->position(), event->modifiers());
    } else {
        updateCursor(event->position());
    }
    updateDragAutoScrollState(event->position());
    event->accept();
}

void TrackCanvasItem::mouseReleaseEvent(QMouseEvent *event) {
    m_lastPointerPosition = event->position();
    if (event->button() == Qt::LeftButton) {
        if (m_dragMode == DragMode::RectSelect) {
            m_dragMode = DragMode::None;
            m_selectionModel.cancelPress();
            commitRubberBandSelection();
        } else if (m_dragMode != DragMode::None) {
            commitDrag();
        }
        disarmDragAutoScroll();
        setSceneLengthExtension(0);
        scheduleSnapshot();
    }
    event->accept();
}

void TrackCanvasItem::stopTouchViewportAnimation() {
    m_wheelController->stop();
    m_viewport.stopAnimation();
}

void TrackCanvasItem::panTouchViewportBy(const QPointF &deltaPixels) {
    // The content follows the finger, so the scroll offset moves the other way.
    m_viewport.scrollBy(-deltaPixels);
}

void TrackCanvasItem::zoomTouchViewportBy(const double horizontalFactor,
                                          const double verticalFactor, const QPointF &anchor) {
    const auto horizontal =
        m_viewport.boundedScale(Qt::Horizontal, m_viewport.horizontalScale() * horizontalFactor);
    const auto vertical =
        m_viewport.boundedScale(Qt::Vertical, m_viewport.verticalScale() * verticalFactor);
    m_viewport.setScale(horizontal, vertical, anchor);
}

EditorTouchTarget::ContentHit
    TrackCanvasItem::touchContentAt(const QPointF &viewportPosition) const {
    const auto hit = hitTest(viewportPosition);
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
    if (m_dragMode == DragMode::RectSelect)
        m_dragMode = DragMode::None;
    else if (m_dragMode != DragMode::None)
        discardDrag();
    disarmDragAutoScroll();
    setSceneLengthExtension(0);
    scheduleSnapshot();
}

bool TrackCanvasItem::touchRelayTextBegin(const QPointF &viewportPosition) {
    return m_titleEditor && m_titleEditor->relayTouchBegin(viewportPosition);
}

void TrackCanvasItem::touchRelayTextMove(const QPointF &viewportPosition) {
    if (m_titleEditor)
        m_titleEditor->relayTouchMove(viewportPosition);
}

void TrackCanvasItem::touchRelayTextEnd(const QPointF &viewportPosition) {
    if (m_titleEditor)
        m_titleEditor->relayTouchEnd(viewportPosition);
}

void TrackCanvasItem::touchRelayTextCancel() {
    if (m_titleEditor)
        m_titleEditor->relayTouchCancel();
}

void TrackCanvasItem::updateRubberBandSelection(const QPointF &position) {
    m_rubberBandEnd = m_viewport.viewportToScene(position);
    scheduleSnapshot();
}

QRectF TrackCanvasItem::rubberBandPhysicalRect(const double dpr) const {
    return QRectF(m_rubberBandStart * dpr, m_rubberBandEnd * dpr).normalized();
}

void TrackCanvasItem::commitRubberBandSelection() {
    const auto dpr = deviceScale();
    const auto selection = rubberBandPhysicalRect(dpr);
    QList<int> ids;
    const auto &tracks = appModel->tracks();
    for (int trackIndex = 0; trackIndex < tracks.size(); ++trackIndex) {
        for (const auto *clip : tracks.at(trackIndex)->clips()) {
            if (selection.intersects(
                    clipModelPhysicalRect(previewOrModelProperties(clip), trackIndex, dpr))) {
                ids.append(clip->id());
            }
        }
    }
    // The first selected clip owns the current track. Both canvases pick front to back.
    std::reverse(ids.begin(), ids.end());
    syncSelection(ids);
}

Qt::Orientations TrackCanvasItem::dragAutoScrollAxes() const {
    if (m_dragMode == DragMode::Move || m_dragMode == DragMode::RectSelect)
        return Qt::Horizontal | Qt::Vertical;
    if (m_dragMode == DragMode::ResizeLeft || m_dragMode == DragMode::ResizeRight)
        return Qt::Horizontal;
    return {};
}

void TrackCanvasItem::prepareDragAutoScroll(const QPointF &pressPosition) {
    m_edgeAutoScroller.prepareDrag(pressPosition);
}

void TrackCanvasItem::disarmDragAutoScroll() {
    m_edgeAutoScroller.stopDrag();
}

void TrackCanvasItem::updateDragAutoScrollState(const QPointF &pointerPosition) {
    const auto axes = dragAutoScrollAxes();
    if (!axes) {
        disarmDragAutoScroll();
        return;
    }

    const QRectF viewportRect(QPointF(), size());
    m_edgeAutoScroller.setDragAxes(axes);
    m_edgeAutoScroller.updateDragState(pointerPosition, viewportRect,
                                       QApplication::startDragDistance());
}

void TrackCanvasItem::onDragAutoScrollFrame(const double dtMs) {
    if (!m_edgeAutoScroller.isDragArmed() || !EditorPointer::isPointerPressed() || !isVisible()) {
        disarmDragAutoScroll();
        return;
    }

    const auto pointerPosition = m_lastPointerPosition;
    const QRectF viewportRect(QPointF(), size());
    const auto step = m_edgeAutoScroller.computeDragStep(pointerPosition, viewportRect, dtMs);
    if (step.x() > 0 && (m_dragMode == DragMode::Move || m_dragMode == DragMode::ResizeRight)) {
        const auto maximumOffset =
            std::max(0.0, m_viewport.tickToSceneX(effectiveSceneLength()) - width());
        if (m_viewport.horizontalOffset() >= maximumOffset - 1.0) {
            const auto visibleTicks = std::max(1, qRound(endTick() - startTick()));
            setSceneLengthExtension(m_sceneLengthExtension + visibleTicks);
        }
    }
    if (!step.isNull())
        m_viewport.scrollBy(step);

    const auto clamped = EdgeAutoScroller::clampToRect(pointerPosition, viewportRect);
    if (m_dragMode == DragMode::RectSelect)
        updateRubberBandSelection(clamped);
    else if (m_dragMode != DragMode::None)
        updateDrag(clamped, m_dragModifiers);
    updateDragAutoScrollState(pointerPosition);
}

void TrackCanvasItem::mouseDoubleClickEvent(QMouseEvent *event) {
    if (const auto hit = hitTest(event->position())) {
        // The title band renames the clip in place, the body keeps opening it
        // in the clip editor.
        if (event->button() == Qt::LeftButton && !hit->pastePreview &&
            titleBandViewportRect(*hit).contains(event->position())) {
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
        if (hit->type == IClip::Singing && !hit->notes.isEmpty()) {
            const auto dpr = deviceScale();
            const auto physicalPosition = m_viewport.viewportToScene(event->position()) * dpr;
            const auto preview = clipPreviewRect(*hit, dpr);
            const auto layout = SingingClipPreview::computeLayout(
                preview, SingingClipPreview::keyIndices(hit->notes),
                SingingClipPreview::maximumNoteHeight * dpr);
            if (preview.contains(physicalPosition) && layout.valid()) {
                targetTick = tickAt(event->position());
                targetKey = layout.keyIndexAt(physicalPosition.y());
            }
        }
        editorViewController->centerPianoRollAt(targetTick, targetKey);
    } else {
        // The virtual append row is an add-track affordance of its own: a
        // double click there appends a track instead of creating a clip.
        if (dragRowAt(event->position()) == appModel->tracks().size()) {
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
    const auto position = mapFromGlobal(event->globalPos());
    TrackEditorMenuContext context;
    context.globalPos = event->globalPos();
    context.rawTick = tickAt(position);
    context.snappedTick = TimelineSnapUtils::snapDown(context.rawTick, snapStep(context.rawTick),
                                                      appModel->timeline());
    if (const auto hit = hitTest(position)) {
        updateClipSelection(*hit, Qt::NoModifier);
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
        syncSelection({});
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
        m_wheelController->stop();
        event->acceptProposedAction();
        m_edgeAutoScroller.stopDrag();
        m_externalDragActive = true;
        m_dropScrollDistanceReached = false;
        m_dropDragStartPos = event->position();
        updateExternalDropOverlay(event->position());
        return;
    }
    EditorCanvasItem::dragEnterEvent(event);
}

void TrackCanvasItem::dragMoveEvent(QDragMoveEvent *event) {
    if (m_externalDragActive && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
        updateExternalDropOverlay(event->position());
        updateExternalDropScrollState(event->position());
        return;
    }
    EditorCanvasItem::dragMoveEvent(event);
}

void TrackCanvasItem::dragLeaveEvent(QDragLeaveEvent *event) {
    if (m_externalDragActive) {
        endExternalDropOverlay();
        event->accept();
        return;
    }
    EditorCanvasItem::dragLeaveEvent(event);
}

void TrackCanvasItem::dropEvent(QDropEvent *event) {
    if (m_externalDragActive && event->mimeData()->hasUrls()) {
        if (const auto slot = dropSlotAt(event->position()))
            emit externalDropRequested(*slot, event->mimeData()->urls());
        endExternalDropOverlay();
        event->acceptProposedAction();
        return;
    }
    EditorCanvasItem::dropEvent(event);
}

std::optional<TrackDropSlot> TrackCanvasItem::dropSlotAt(const QPointF &viewportPosition) const {
    const auto scenePos = m_viewport.viewportToScene(viewportPosition);
    if (scenePos.y() < 0)
        return std::nullopt;
    const auto unit = m_viewport.sceneYToUnit(scenePos.y());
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
    m_dropSlot = dropSlotAt(viewportPosition);
    scheduleSnapshot();
}

void TrackCanvasItem::endExternalDropOverlay() {
    m_externalDragActive = false;
    m_dropSlot.reset();
    m_dropScrollDistanceReached = false;
    m_edgeAutoScroller.stopDrag();
    scheduleSnapshot();
}

void TrackCanvasItem::updateExternalDropScrollState(const QPointF &viewportPosition) {
    if (!m_externalDragActive)
        return;
    if (!m_dropScrollDistanceReached) {
        if ((viewportPosition - m_dropDragStartPos).manhattanLength() <
            QApplication::startDragDistance())
            return;
        m_dropScrollDistanceReached = true;
    }
    const QRectF viewportRect(QPointF(0, 0), size());
    const auto velocity = EdgeAutoScroller::velocity(viewportPosition, viewportRect, Qt::Vertical,
                                                     m_edgeAutoScroller.config());
    const bool inHotZone = !velocity.isNull();
    if (inHotZone && !m_edgeAutoScroller.isRunning())
        m_edgeAutoScroller.start();
    else if (!inHotZone && m_edgeAutoScroller.isRunning())
        m_edgeAutoScroller.stop();
}

void TrackCanvasItem::onExternalDropScrollFrame(const double dtMs) {
    // Safety net: stop if the drag ended without us seeing the event
    if (!m_externalDragActive || QGuiApplication::mouseButtons() == Qt::NoButton || !isVisible()) {
        m_edgeAutoScroller.stop();
        return;
    }
    const auto pointerPos = QPointF(mapFromGlobal(QCursor::pos()));
    const QRectF viewportRect(QPointF(0, 0), size());
    const auto step = m_edgeAutoScroller.computeStep(pointerPos, viewportRect, Qt::Vertical, dtMs);
    if (step.y() != 0)
        m_viewport.scrollBy({0.0, static_cast<double>(step.y())});
    const auto clamped = EdgeAutoScroller::clampToRect(pointerPos, viewportRect);
    updateExternalDropOverlay(clamped);
    // Stop the timer once the pointer left the hot zone (it may re-enter later)
    updateExternalDropScrollState(pointerPos);
}

void TrackCanvasItem::appendDropOverlay(EditorRhiFrameData &frame, const double dpr) const {
    if (!m_externalDragActive || !m_dropSlot)
        return;
    const auto slot = *m_dropSlot;
    const auto trackHeightPx = trackHeight * scaleY();
    const auto top = slot.trackIndex * trackHeightPx - m_viewport.verticalOffset();
    const auto right = width() * dpr;
    EditorRhiGeometry::appendRect(frame.solidVertices,
                                  QRectF(0, top * dpr, right, trackHeightPx * dpr),
                                  m_dropHighlightColor);
    EditorRhiGeometry::appendPixelAlignedHorizontalLine(frame.solidVertices, top * dpr, 0.0,
                                                        right, m_dropIndicatorColor);
    EditorRhiGeometry::appendPixelAlignedHorizontalLine(frame.solidVertices,
                                                        (top + trackHeightPx) * dpr, 0.0, right,
                                                        m_dropIndicatorColor);
    const auto bottom =
        ((appModel->tracks().size() + 1) * trackHeightPx - m_viewport.verticalOffset()) * dpr;
    EditorRhiGeometry::appendPixelAlignedVerticalLine(
        frame.solidVertices, physicalViewportX(slot.snappedTick, dpr), 0.0, bottom,
        m_dropIndicatorColor);
}

void TrackCanvasItem::appendSplitPreviewOverlay(EditorRhiFrameData &frame, const double dpr) const {
    if (!m_splitPreviewActive || m_splitPreviewTrackIndex < 0)
        return;

    // Same forked-line geometry as the piano roll's split tool indicator
    constexpr double extensionLength = 8.0;
    constexpr double forkLength = 6.0;
    constexpr double forkAngle = 45.0;
    const auto trackHeightPx = trackHeight * scaleY();
    const auto x = physicalViewportX(m_splitPreviewTick, dpr);
    const auto top = m_splitPreviewTrackIndex * trackHeightPx - m_viewport.verticalOffset();
    const auto lineTop = (top - extensionLength) * dpr;
    const auto lineBottom = (top + trackHeightPx + extensionLength) * dpr;
    const auto forkAngleRad = forkAngle * std::numbers::pi / 180.0;
    const auto forkOffsetX = forkLength * std::sin(forkAngleRad) * dpr;
    const auto forkOffsetY = forkLength * std::cos(forkAngleRad) * dpr;
    const QColor color(255, 100, 100);

    const auto appendSegment = [&frame, dpr, &color](const QPointF &from, const QPointF &to) {
        EditorRhiGeometry::appendAntialiasedStroke(frame.solidVertices, {from, to}, 2.0 * dpr,
                                                   color);
    };
    appendSegment({x, lineTop}, {x, lineBottom});
    appendSegment({x, lineTop}, {x - forkOffsetX, lineTop - forkOffsetY});
    appendSegment({x, lineTop}, {x + forkOffsetX, lineTop - forkOffsetY});
    appendSegment({x, lineBottom}, {x - forkOffsetX, lineBottom + forkOffsetY});
    appendSegment({x, lineBottom}, {x + forkOffsetX, lineBottom + forkOffsetY});
}

QColor TrackCanvasItem::dropHighlightColor() const {
    return m_dropHighlightColor;
}

void TrackCanvasItem::setDropHighlightColor(const QColor &color) {
    if (m_dropHighlightColor == color)
        return;
    m_dropHighlightColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::dropIndicatorColor() const {
    return m_dropIndicatorColor;
}

void TrackCanvasItem::setDropIndicatorColor(const QColor &color) {
    if (m_dropIndicatorColor == color)
        return;
    m_dropIndicatorColor = color;
    scheduleSnapshot();
}

void TrackCanvasItem::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        discardDrag();
        event->accept();
        return;
    }
    const auto hasSelection = !appStatus->selectedClips.get().isEmpty();
    const auto step = event->modifiers() == Qt::AltModifier ? 1 : nudgeStep();
    if (hasSelection) {
        switch (event->key()) {
            case Qt::Key_Left:
            case Qt::Key_Right:
                nudgeSelection(event->key() == Qt::Key_Left ? -step : step, 0);
                event->accept();
                return;
            case Qt::Key_Up:
            case Qt::Key_Down:
                nudgeSelection(0, event->key() == Qt::Key_Up ? -1 : 1);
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
    if (m_dragMode == DragMode::None && !m_touchController->isGestureActive())
        updateCursor(event->position());
    event->accept();
}

void TrackCanvasItem::hoverLeaveEvent(QHoverEvent *event) {
    unsetCursor();
    EditorCanvasItem::hoverLeaveEvent(event);
}

void TrackCanvasItem::mouseUngrabEvent() {
    if (m_dragMode != DragMode::None)
        cancelTouchPointerInteraction();
    EditorCanvasItem::mouseUngrabEvent();
}

void TrackCanvasItem::rebuildSnapshot(EditorRhiFrameData &frame) {
    const auto dpr = deviceScale();
    frame.solidVertices.clear();
    frame.drawList.clear();
    frame.clearColor = Qt::transparent;
    // Subtract the camera in double precision before packing viewport geometry into GPU floats.
    m_pixels = rasterCoordinates();
    frame.physicalCameraOffset = m_pixels.sceneGraphCamera;
    m_glyphAtlas.beginFrame();
    const QRectF canvas(QPointF(), size() * dpr);
    m_clipPaint.append(frame.solidVertices, canvas, m_pixels.rasterCamera,
                       canvas.adjusted(-1, -1, 1, 1),
                       {m_backgroundColor, {}, {}, 6.0 * dpr, 0.0, 0.0});
    appendGrid(frame, dpr);
    appendClips(frame, dpr);
    // The loading ring turns on its own, so the ticker runs only while a visible clip still has no
    // waveform to draw.
    const bool hintAnimated = m_presentationEnabled && EditorInputSurface(this).isVisible() && std::any_of(
        m_clipSnapshots.cbegin(), m_clipSnapshots.cend(), [](const ClipSnapshot &snapshot) {
            return snapshot.loadState == AppGlobal::AudioClipLoadState::Loading;
        });
    if (hintAnimated && !m_hintTicker.isActive())
        m_hintTicker.start();
    else if (!hintAnimated && m_hintTicker.isActive())
        m_hintTicker.stop();
    appendPreviousPlayhead(frame.solidVertices, physicalViewportX(m_lastPlaybackPosition, dpr), {},
                           m_lastPlayPosIndicatorColor);
    appendDropOverlay(frame, dpr);
    appendSplitPreviewOverlay(frame, dpr);
    if (m_dragMode == DragMode::RectSelect) {
        const auto rect = rubberBandPhysicalRect(dpr).translated(-m_viewport.offset() * dpr);
        const auto radius = EditorItemGeometry::adaptiveCornerRadius(rect, 6.0 * dpr);
        m_clipPaint.append(frame.solidVertices, rect, m_pixels.rasterCamera,
                           QRectF(QPointF(), physicalViewportSize()).adjusted(-1, -1, 1, 1),
                           {m_rubberBandFillColor, {}, m_rubberBandBorderColor, radius, 0.0,
                            1.5 * dpr});
    }
    frame.drawList.finish(frame.solidVertices.size());
    m_glyphAtlas.populateTextureBatches(frame.textureBatches);
}

void TrackCanvasItem::rebuildModelConnections() {
    for (const auto *track : appModel->tracks()) {
        disconnect(track, nullptr, this, nullptr);
        ObjectContext::connect(track, &Track::propertyChanged, this, &TrackCanvasItem::scheduleSnapshot);
        ObjectContext::connect(track, &Track::clipChanged, this, [this](Track::ClipChangeType, Clip *) {
            rebuildModelConnections();
            scheduleSnapshot();
        });
        for (const auto *clip : track->clips()) {
            disconnect(clip, nullptr, this, nullptr);
            ObjectContext::connect(clip, &Clip::propertyChanged, this, [this, clip] {
                if (const auto sampler = m_audioWaveformSamplers.value(clip->id()))
                    sampler->invalidate();
                // A property write moves or repaints the target, which ends an
                // open rename. The commit path has already closed the session,
                // so this only fires for changes coming from elsewhere.
                if (clip->id() == m_titleEditingClipId)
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
    // Load-state edges carry no model signal: a resolution starts without touching the clip and a
    // decode ends by writing audioInfo, so the canvas listens to the controller directly.
    if (!m_loadStateConnected) {
        m_loadStateConnected = true;
        ObjectContext::connect(audioDecodingController, &AudioDecodingController::loadStateChanged, this,
                &TrackCanvasItem::scheduleSnapshot);
    }
}

double TrackCanvasItem::physicalViewportX(const double tick, const double dpr) const {
    return (m_viewport.tickToSceneX(tick) - m_viewport.horizontalOffset()) * dpr;
}

void TrackCanvasItem::appendGrid(EditorRhiFrameData &frame, const double dpr) const {
    const auto physicalSize = physicalViewportSize();
    const auto right = physicalSize.width();
    if (appStatus->selectedTrackIndex >= 0) {
        const auto top = appStatus->selectedTrackIndex * trackHeight * scaleY() -
                         m_viewport.verticalOffset();
        EditorRhiGeometry::appendRect(
            frame.solidVertices, QRectF(0, top * dpr, right, trackHeight * scaleY() * dpr),
            m_selectedTrackColor);
    }
    TimelineLineEmitter emitter;
    // Full-width and full-height strokes cover the last client pixel even when
    // the viewport ends halfway through a device pixel.
    emitter.emitLines(
        appModel->timeline(), 128, m_viewport.startTick(), m_viewport.endTick(), width(),
        m_barLineColor, m_beatLineColor, m_commonLineColor,
        [this, &frame, dpr, bottom = physicalSize.height()](const int tick, const QColor &color) {
            EditorRhiGeometry::appendAntialiasedVerticalLine(
                frame.solidVertices, physicalViewportX(tick, dpr), -dpr, bottom + dpr, dpr,
                color, m_pixels.rasterCamera.x());
        });
    for (int row = 1; row <= appModel->tracks().size(); ++row) {
        const auto y = (row * trackHeight * scaleY() - m_viewport.verticalOffset()) * dpr;
        EditorRhiGeometry::appendAntialiasedHorizontalLine(
            frame.solidVertices, y, -dpr, right + dpr, dpr, m_commonLineColor,
            m_pixels.rasterCamera.y());
    }
}

void TrackCanvasItem::appendClips(EditorRhiFrameData &frame, const double dpr) {
    m_clipSnapshots.clear();
    m_copyGhostSnapshots.clear();
    QSet<int> sampledAudioClipIds;
    const auto visiblePhysical = QRectF(m_viewport.visibleSceneRect().topLeft() * dpr,
                                        m_viewport.visibleSceneRect().size() * dpr)
                                     .adjusted(-width() * dpr, 0, width() * dpr, 0);
    const auto samplePreview = [&](const Clip *clip, ClipSnapshot &snapshot) {
        const auto *audio = qobject_cast<const AudioClip *>(clip);
        if (!audio || snapshot.loadState != AppGlobal::AudioClipLoadState::Loaded)
            return;
        sampledAudioClipIds.insert(snapshot.id);
        auto &sampler = m_audioWaveformSamplers[snapshot.id];
        if (!sampler)
            sampler = std::make_shared<AudioWaveformSampler>();
        sampler->setPath(audio->path());
        snapshot.waveform = sampleAudioWaveform(*sampler, audio->audioInfo(), snapshot, dpr);
    };
    const auto &tracks = appModel->tracks();
    for (int trackIndex = 0; trackIndex < tracks.size(); ++trackIndex) {
        for (const auto *clip : tracks.at(trackIndex)->clips()) {
            // The copy preview is culled on its own rect: scrolling can take the
            // source out of the viewport while the copy stays under the pointer.
            if (auto ghost = buildCopyGhostSnapshot(clip, trackIndex, dpr, visiblePhysical)) {
                samplePreview(clip, *ghost);
                m_copyGhostSnapshots.append(std::move(*ghost));
            }
            auto snapshot = buildClipSnapshot(clip, trackIndex, dpr, visiblePhysical, {});
            if (!snapshot)
                continue;
            samplePreview(clip, *snapshot);
            m_clipSnapshots.append(std::move(*snapshot));
            appendClip(frame, m_clipSnapshots.constLast(), dpr);
        }
    }
    // The copies sit above every clip they came from, the way the paste preview does.
    for (const auto &ghost : m_copyGhostSnapshots)
        appendClip(frame, ghost, dpr);
    for (const auto &preview : m_pastePreviewSnapshots) {
        if (visiblePhysical.intersects(preview.paintPhysicalRect))
            appendClip(frame, preview, dpr);
    }
    for (auto iterator = m_audioWaveformSamplers.begin();
         iterator != m_audioWaveformSamplers.end();) {
        if (sampledAudioClipIds.contains(iterator.key()))
            ++iterator;
        else
            iterator = m_audioWaveformSamplers.erase(iterator);
    }
}

void TrackCanvasItem::appendClip(EditorRhiFrameData &frame, const ClipSnapshot &clip,
                                 const double dpr) {
    const auto &palette = *AppColorPalette::instance();
    auto fill = palette.clipBackground(clip.colorIndex);
    auto selectedFill = palette.clipBackgroundSelected(clip.colorIndex);
    auto transparent = palette.clipBackgroundTransparent(clip.colorIndex);
    auto foreground = palette.clipForeground(clip.colorIndex);
    auto border = clip.selected ? m_clipSelectedBorderColor : fill;
    if (clip.pastePreview) {
        constexpr double opacity = 0.35;
        for (auto *color : {&fill, &selectedFill, &transparent, &foreground, &border})
            color->setAlphaF(color->alphaF() * opacity);
    }
    const auto camera = m_viewport.offset() * dpr;
    const auto paintRect = clip.paintPhysicalRect.translated(-camera);
    const auto radius = EditorItemGeometry::adaptiveCornerRadius(
        paintRect, EditorItemGeometry::clipCornerRadius * dpr);
    const auto titleHeight = EditorItemGeometry::clipTitleHeight * dpr;
    const auto preview = clipPreviewRect(clip, dpr).translated(-camera);
    // The title owns its own strip only while the body below it is tall enough
    // for a preview. The test runs on logical units so both backends share it.
    const auto hasPreview =
        EditorItemGeometry::clipHasTitleStrip(EditorItemGeometry::scaledRect(paintRect, 1.0 / dpr));
    const auto titleColor = clip.selected ? selectedFill : fill;
    const auto band =
        hasPreview ? titleHeight - EditorItemGeometry::clipVerticalPadding * dpr : 0.0;
    const auto penWidth =
        clip.selected || clip.active ? EditorItemGeometry::clipBorderWidth * dpr : 0.0;
    m_clipPaint.append(frame.solidVertices, paintRect, m_pixels.rasterCamera,
                       QRectF(QPointF(), physicalViewportSize()).adjusted(-1, -1, 1, 1),
                       {hasPreview ? transparent : titleColor, titleColor, border, radius, band,
                        penWidth});

    QFont font = canvasFont();
    const QFontMetricsF metrics(font);
    const auto modelRect = clip.modelPhysicalRect.translated(-camera);
    const auto titleLeft =
        modelRect.left() > 0.0 ? paintRect.left() : EditorItemGeometry::clipHorizontalPadding * dpr;
    const auto titleWidth = modelRect.right() - std::max(0.0, modelRect.left()) -
                            EditorItemGeometry::clipBorderWidth * 2.0 * dpr;
    constexpr double iconWidth = 4.0;
    // An open inline rename is the only place the name shows.
    if (!clip.titleEditing &&
        metrics.horizontalAdvance(clip.title) * dpr + iconWidth * dpr <= titleWidth &&
        metrics.height() * dpr <= titleHeight) {
        const auto textTop =
            hasPreview ? paintRect.top()
                       : paintRect.top() + (paintRect.height() - metrics.height() * dpr) * 0.5;
        // The first glyph can antialias into the padding before its layout origin.
        const QRectF textClip(titleLeft, paintRect.top(), titleWidth,
                              hasPreview ? titleHeight : paintRect.height());
        const QPointF textOrigin(titleLeft + iconWidth * dpr, textTop);
        const auto textSpan = m_glyphAtlas.appendText(
            clip.title, font, textOrigin, foreground, textClip,
            dpr, m_pixels.rasterCamera, m_pixels.windowPixelOrigin,
            clip.selected ? selectedFill : fill, (textOrigin - modelRect.topLeft()) / dpr);
        frame.drawList.appendTexture(textSpan, frame.solidVertices.size());
    }

    if (!hasPreview || preview.width() < 16.0 * dpr || preview.height() < 32.0 * dpr)
        return;
    if (clip.type == IClip::Singing && !clip.notes.isEmpty()) {
        const auto layout =
            SingingClipPreview::computeLayout(preview, SingingClipPreview::keyIndices(clip.notes),
                                              SingingClipPreview::maximumNoteHeight * dpr);
        const auto noteHeight = layout.noteHeight;
        const auto high = layout.highestKeyIndex;
        const auto contentTop = layout.contentTop;
        const auto noteColor = clip.selected ? selectedFill : fill;
        for (const auto &note : clip.notes) {
            const auto start = std::max(clip.visibleStartTick, clip.contentStartTick + note.rStart);
            const auto end =
                std::min(clip.visibleEndTick, clip.contentStartTick + note.rStart + note.length);
            if (end <= start)
                continue;
            const auto left = std::max(preview.left(), physicalViewportX(start, dpr));
            const auto right = std::min(preview.right(), physicalViewportX(end, dpr));
            const auto top = contentTop + (high - note.keyIndex) * noteHeight;
            EditorRhiGeometry::appendAntialiasedRect(
                frame.solidVertices, QRectF(left, top, right - left, noteHeight), noteColor,
                m_pixels.rasterCamera);
        }

        const QRectF pianoRollRect = appStatus->pianoRollVisibleRect;
        if (clip.active && !pianoRollRect.isNull() && !pianoRollRect.isEmpty()) {
            const auto overlayStart = std::max(pianoRollRect.left() + clip.contentStartTick,
                                               static_cast<double>(clip.visibleStartTick));
            const auto overlayEnd = std::min(pianoRollRect.right() + clip.contentStartTick,
                                             static_cast<double>(clip.visibleEndTick));
            if (overlayEnd > overlayStart) {
                const auto overlayTop = contentTop + (high - pianoRollRect.bottom()) * noteHeight;
                const auto overlayBottom = contentTop + (high - pianoRollRect.top()) * noteHeight;
                const QRectF overlay(QPointF(physicalViewportX(overlayStart, dpr), overlayTop),
                                     QPointF(physicalViewportX(overlayEnd, dpr), overlayBottom));
                const auto overlayColor = palette.clipBorder(clip.colorIndex);
                const auto overlayRadius = EditorItemGeometry::adaptiveCornerRadius(
                    overlay, EditorItemGeometry::clipCornerRadius * dpr);
                m_clipPaint.append(frame.solidVertices, overlay, m_pixels.rasterCamera, preview,
                                   {Qt::transparent, {}, overlayColor, overlayRadius, 0.0,
                                    1.2 * dpr});
            }
        }
    } else if (clip.type == IClip::Audio) {
        const auto waveformColor = clip.selected ? selectedFill : fill;
        if (clip.loadState != AppGlobal::AudioClipLoadState::Loaded) {
            const auto isMissing = clip.loadState == AppGlobal::AudioClipLoadState::Missing;
            auto textColor = waveformColor;
            if (isMissing)
                textColor.setAlphaF(textColor.alphaF() * 0.5);
            const auto text = isMissing
                                  ? QCoreApplication::translate("AudioClipView", "File missing")
                                  : QCoreApplication::translate("AudioClipView", "Loading...");
            const QFont font = canvasFont();
            const QFontMetricsF metrics(font);
            const QSizeF textSize(std::ceil(metrics.horizontalAdvance(text) * dpr),
                                  std::ceil(metrics.height() * dpr));
            // Centre inside the visible slice of the clip: on a long clip scrolled away from its
            // middle, the geometric centre is off-screen and the hint would never be seen.
            const auto labelRect = preview.intersected(QRectF(QPointF(), QSizeF(size()) * dpr));
            if (labelRect.isEmpty())
                return;
            auto topLeft =
                labelRect.center() - QPointF(textSize.width() * 0.5, textSize.height() * 0.5);
            if (!isMissing) {
                // Same layout and same centreline as the QGraphics backend, only in physical pixels
                const auto block = AudioLoadHint::layout(labelRect, textSize.width(), dpr);
                auto trackColor = textColor;
                trackColor.setAlphaF(trackColor.alphaF() * AudioLoadHint::trackAlpha);
                QVector<EditorRhiSolidVertex> ringVertices;
                EditorRhiGeometry::appendAntialiasedStroke(
                    ringVertices,
                    AudioLoadHint::trackCenterline(block.ringCenter, block.ringRadius),
                    AudioLoadHint::ringStrokeWidth * dpr, trackColor);
                EditorRhiGeometry::appendAntialiasedStroke(
                    ringVertices,
                    AudioLoadHint::arcCenterline(block.ringCenter, block.ringRadius,
                                                 AudioLoadHint::clockMs()),
                    AudioLoadHint::ringStrokeWidth * dpr, textColor);
                EditorRhiGeometry::appendClippedTriangles(frame.solidVertices, ringVertices,
                                                          labelRect);
                topLeft.setX(block.textLeft);
            }
            const auto textSpan = m_glyphAtlas.appendText(
                text, font, topLeft, textColor, labelRect, dpr, m_pixels.rasterCamera,
                m_pixels.windowPixelOrigin);
            frame.drawList.appendTexture(textSpan, frame.solidVertices.size());
            return;
        }
        WaveformRhiUtils::appendWaveform(frame.solidVertices, clip.waveform, preview, waveformColor,
                                         dpr, m_pixels.rasterCamera, m_viewport.offset());
    }
}

void TrackCanvasItem::appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const {
    const auto dpr = deviceScale();
    EditorRhiGeometry::appendAntialiasedVerticalOverlay(
        rects, physicalViewportX(m_playbackPosition, dpr) - m_pixels.rasterCamera.x(), 0.0,
        physicalViewportSize().height(), dpr, m_playPosIndicatorColor);
    const auto offset = m_pixels.rasterCamera.x() - m_pixels.sceneGraphCamera.x();
    for (auto &rect : rects)
        rect.physicalViewportRect.translate(offset, 0.0);
}

std::optional<TrackCanvasItem::ClipSnapshot>
    TrackCanvasItem::buildClipSnapshot(const Clip *clip, const int trackIndex, const double dpr,
                                       const QRectF &visible, const ClipDisplay &display) const {
    const auto props = display.properties ? *display.properties : previewOrModelProperties(clip);
    // A copy gesture keeps the placements for its ghosts, so the originals must
    // not read them here.
    const auto placement = m_copyDrag ? m_placements.cend() : m_placements.constFind(clip->id());
    const auto displayTrack = display.trackIndex >= 0
                                  ? display.trackIndex
                                  : (placement != m_placements.cend() ? placement->trackIndex
                                                                     : trackIndex);
    ClipSnapshot result;
    result.modelPhysicalRect = clipModelPhysicalRect(props, displayTrack, dpr);
    result.paintPhysicalRect = EditorItemGeometry::clipPaintRect(result.modelPhysicalRect, dpr);
    if (!visible.intersects(result.paintPhysicalRect))
        return std::nullopt;
    result.id = clip->id();
    result.trackIndex = displayTrack;
    // A placement on the append row has no track yet, so the preview keeps the
    // colour of the track the clip is leaving.
    const auto colorRow =
        displayTrack < appModel->tracks().size() ? displayTrack : trackIndex;
    result.colorIndex = appModel->tracks().at(colorRow)->colorIndex();
    result.type = clip->clipType();
    result.contentStartTick = props.start;
    result.contentLength = props.length;
    result.visibleStartTick = props.start + props.clipStart;
    result.visibleEndTick = result.visibleStartTick + props.clipLen;
    result.selected = !display.pastePreview &&
                      (m_dragMode == DragMode::RectSelect
                           ? rubberBandPhysicalRect(dpr).intersects(result.modelPhysicalRect)
                           : appStatus->selectedClips.get().contains(clip->id()));
    result.active = display.pastePreview ? false : appStatus->activeClipId == clip->id();
    result.pastePreview = display.pastePreview;
    result.title = commonClipTitle(props, clip->id(), scaleX(), scaleY());
    result.titleEditing = display.pastePreview ? false : clip->id() == m_titleEditingClipId;
    if (const auto audio = qobject_cast<const AudioClip *>(clip)) {
        result.loadState = audioDecodingController->loadState(audio);
    }
    if (const auto singing = qobject_cast<const SingingClip *>(clip)) {
        const auto singerName =
            singing->singerInfo().displayName(UiLanguageManager::currentBcp47Candidates());
        const auto speakerName = SpeakerMixDisplayUtils::speakerDisplayName(
            singing->singerInfo(), singing->speakerInfo(), singing->speakerMixData());
        result.title +=
            QStringLiteral("%1%2 ")
                .arg(singerName.isEmpty() ? tr("(No singer)") : singerName,
                     speakerName.isEmpty() ? QString() : QStringLiteral(" / ") + speakerName);
        for (const auto *note : singing->notes()) {
            result.notes.append({note->id(), note->localStart(), note->length(), note->keyIndex()});
        }
        result.notes = SingingClipPreview::projectNotes(result.notes, result.active,
                                                        appStatus->pianoRollNoteEditPreview.get(),
                                                        appStatus->pianoRollNoteErasePreview.get());
    }
    return result;
}

// The duplicate a Ctrl drag paints under the pointer. It has no model identity:
// the copies only exist once the gesture commits.
std::optional<TrackCanvasItem::ClipSnapshot>
    TrackCanvasItem::buildCopyGhostSnapshot(const Clip *clip, const int trackIndex,
                                            const double dpr, const QRectF &visible) const {
    if (!m_copyDrag)
        return std::nullopt;
    const auto placement = m_placements.constFind(clip->id());
    if (placement == m_placements.cend())
        return std::nullopt;
    return buildClipSnapshot(clip, trackIndex, dpr, visible,
                             {.properties = &placement->properties,
                              .trackIndex = placement->trackIndex,
                              .pastePreview = true});
}

QRectF TrackCanvasItem::clipModelPhysicalRect(const Clip::ClipCommonProperties &properties,
                                              const int trackIndex, const double dpr) const {
    const auto left = m_viewport.tickToSceneX(properties.start + properties.clipStart) * dpr;
    const auto right =
        m_viewport.tickToSceneX(properties.start + properties.clipStart + properties.clipLen) * dpr;
    return {left, trackIndex * trackHeight * scaleY() * dpr, right - left,
            trackHeight * scaleY() * dpr};
}

QRectF TrackCanvasItem::clipPreviewRect(const ClipSnapshot &clip, const double dpr) {
    const auto titleHeight = EditorItemGeometry::clipTitleHeight * dpr;
    return {clip.paintPhysicalRect.left(), clip.paintPhysicalRect.top() + titleHeight,
            clip.paintPhysicalRect.width(), clip.paintPhysicalRect.height() - titleHeight};
}

AudioWaveformSampler::Result TrackCanvasItem::sampleAudioWaveform(AudioWaveformSampler &sampler,
                                                                  const AudioInfoModel &audioInfo,
                                                                  const ClipSnapshot &clip,
                                                                  const double dpr) const {
    const auto previewPhysical = clipPreviewRect(clip, dpr);
    const auto previewScene = QRectF(previewPhysical.left() / dpr, previewPhysical.top() / dpr,
                                     previewPhysical.width() / dpr, previewPhysical.height() / dpr);
    const auto &timeline = appModel->timeline();
    return sampler.sample({
        .audioInfo = &audioInfo,
        .timeline = &timeline,
        .materialStartTick = clip.contentStartTick,
        .visibleStartTick = clip.visibleStartTick,
        .previewSceneRect = previewScene,
        .visibleSceneRect = m_viewport.visibleSceneRect(),
        .horizontalScale = scaleX(),
        .pixelsPerQuarterNote = pixelsPerQuarterNote,
        .leftMarginPx = m_leftMarginPx,
        .devicePixelRatio = dpr,
    });
}

void TrackCanvasItem::showTrackPastePreview(const TrackPastePreviewData &data,
                                            const int previewTick, const int baseTrackIndex) {
    m_pastePreviewSnapshots.clear();
    if (data.clips.isEmpty() || appModel->tracks().isEmpty()) {
        scheduleSnapshot();
        return;
    }

    auto firstClipStart = data.clips.first().properties.start;
    for (const auto &clip : data.clips)
        firstClipStart = std::min(firstClipStart, clip.properties.start);

    const auto dpr = deviceScale();
    m_pastePreviewSnapshots.reserve(data.clips.size());
    for (const auto &clip : data.clips) {
        const auto targetTrackIndex = std::clamp(baseTrackIndex + clip.trackIndexOffset, 0,
                                                 static_cast<int>(appModel->tracks().size()) - 1);
        const auto *targetTrack = appModel->tracks().at(targetTrackIndex);
        auto properties = clip.properties;
        properties.start = previewTick + clip.properties.start - firstClipStart;

        ClipSnapshot snapshot;
        snapshot.trackIndex = targetTrackIndex;
        snapshot.colorIndex = targetTrack->colorIndex();
        snapshot.type = clip.type;
        snapshot.contentStartTick = properties.start;
        snapshot.contentLength = properties.length;
        snapshot.visibleStartTick = properties.start + properties.clipStart;
        snapshot.visibleEndTick = snapshot.visibleStartTick + properties.clipLen;
        snapshot.title = commonClipTitle(properties, -1, scaleX(), scaleY());
        snapshot.pastePreview = true;
        snapshot.modelPhysicalRect = clipModelPhysicalRect(properties, targetTrackIndex, dpr);
        snapshot.paintPhysicalRect =
            EditorItemGeometry::clipPaintRect(snapshot.modelPhysicalRect, dpr);

        if (clip.type == IClip::Singing) {
            const auto singerName =
                targetTrack->singerInfo().displayName(UiLanguageManager::currentBcp47Candidates());
            const auto speakerName = SpeakerMixDisplayUtils::speakerDisplayName(
                targetTrack->singerInfo(), targetTrack->speakerInfo(),
                targetTrack->speakerMixData());
            snapshot.title +=
                QStringLiteral("%1%2 ")
                    .arg(singerName.isEmpty() ? tr("(No singer)") : singerName,
                         speakerName.isEmpty() ? QString() : QStringLiteral(" / ") + speakerName);
            for (const auto &note : clip.notes)
                snapshot.notes.append({-1, note.start, note.length, note.key});
        } else if (clip.type == IClip::Audio) {
            AudioWaveformSampler sampler;
            sampler.setPath(clip.audioPath);
            snapshot.waveform = sampleAudioWaveform(sampler, clip.audioInfo, snapshot, dpr);
        }
        m_pastePreviewSnapshots.append(std::move(snapshot));
    }
    scheduleSnapshot();
}

void TrackCanvasItem::clearTrackPastePreview() {
    if (m_pastePreviewSnapshots.isEmpty())
        return;
    m_pastePreviewSnapshots.clear();
    scheduleSnapshot();
}

void TrackCanvasItem::showTrackSplitPreview(const TrackSplitPreviewData &data) {
    if (data.trackIndex < 0)
        return;
    if (m_splitPreviewActive && m_splitPreviewTrackIndex == data.trackIndex &&
        m_splitPreviewTick == data.splitTick)
        return;
    m_splitPreviewActive = true;
    m_splitPreviewTrackIndex = data.trackIndex;
    m_splitPreviewTick = data.splitTick;
    scheduleSnapshot();
}

void TrackCanvasItem::clearTrackSplitPreview() {
    if (!m_splitPreviewActive)
        return;
    m_splitPreviewActive = false;
    m_splitPreviewTrackIndex = -1;
    m_splitPreviewTick = 0;
    scheduleSnapshot();
}

std::optional<TrackCanvasItem::ClipSnapshot>
    TrackCanvasItem::hitTest(const QPointF &viewportPosition) const {
    // Input may arrive between a viewport or model change and the queued paint.
    const_cast<TrackCanvasItem *>(this)->ensureSnapshot();
    const auto physicalScene = m_viewport.viewportToScene(viewportPosition) * deviceScale();
    for (auto iterator = m_clipSnapshots.crbegin(); iterator != m_clipSnapshots.crend(); ++iterator)
        if (iterator->modelPhysicalRect.contains(physicalScene))
            return *iterator;
    return std::nullopt;
}

int TrackCanvasItem::trackIndexAt(const QPointF &viewportPosition) const {
    const auto unit = m_viewport.sceneYToUnit(m_viewport.viewportToScene(viewportPosition).y());
    const auto index = static_cast<int>(std::floor(unit));
    return index >= 0 && index < appModel->tracks().size() ? index : -1;
}

int TrackCanvasItem::dragRowAt(const QPointF &viewportPosition) const {
    const auto unit = m_viewport.sceneYToUnit(m_viewport.viewportToScene(viewportPosition).y());
    if (unit < 0.0)
        return -1;
    // The append row is row `size`; the empty area below it clamps here too.
    return std::min(static_cast<int>(std::floor(unit)),
                    static_cast<int>(appModel->tracks().size()));
}

QRectF TrackCanvasItem::titleBandViewportRect(const ClipSnapshot &clip) const {
    const auto dpr = deviceScale();
    if (dpr <= 0.0)
        return {};
    // Paint geometry is physical; the title band is expressed in logical units
    // so both backends read the same constants.
    const auto logicalPaintRect = EditorItemGeometry::scaledRect(clip.paintPhysicalRect, 1.0 / dpr);
    if (!EditorItemGeometry::clipHasTitleStrip(logicalPaintRect))
        return {};
    const auto band = EditorItemGeometry::clipTitleBand(logicalPaintRect);
    if (band.isEmpty())
        return {};
    return band.translated(-m_viewport.offset());
}

TrackCanvasItem::ClipPresentation TrackCanvasItem::presentationOf(const ClipSnapshot &clip) const {
    const auto sceneRect = EditorItemGeometry::scaledRect(clip.modelPhysicalRect, 1.0 / deviceScale());
    return {clip.id, clip.type, clip.trackIndex, clip.contentStartTick, clip.contentLength, clip.visibleStartTick,
            clip.visibleEndTick, sceneRect.translated(-m_viewport.offset()), titleBandViewportRect(clip),
            clip.selected, clip.active, clip.titleEditing,
            clip.waveform.geometry != AudioWaveformSampler::Geometry::None};
}

std::optional<TrackCanvasItem::ClipPresentation> TrackCanvasItem::clipPresentation(int id) const {
    const SingletonRegistry::Scope scope(m_context);
    const_cast<TrackCanvasItem *>(this)->ensureSnapshot();
    for (const auto &clip : m_clipSnapshots)
        if (clip.id == id)
            return presentationOf(clip);
    return std::nullopt;
}

QList<TrackCanvasItem::ClipPresentation> TrackCanvasItem::pastePreviewPresentations() const {
    const SingletonRegistry::Scope scope(m_context);
    const_cast<TrackCanvasItem *>(this)->ensureSnapshot();
    QList<ClipPresentation> result;
    for (const auto &clip : m_pastePreviewSnapshots) {
        const auto presentation = presentationOf(clip);
        if (boundingRect().intersects(presentation.viewportRect))
            result.append(presentation);
    }
    return result;
}

int TrackCanvasItem::clipIdAt(const QPointF &position) const {
    const SingletonRegistry::Scope scope(m_context);
    const auto clip = hitTest(position);
    return clip ? clip->id : -1;
}

void TrackCanvasItem::beginClipTitleEdit(const ClipSnapshot &clip) {
    if (!m_titleEditor || clip.id < 0 || clip.pastePreview)
        return;
    const auto band = titleBandViewportRect(clip);
    if (band.isEmpty())
        return;
    const auto *modelClip = appModel->findClipById(clip.id);
    if (!modelClip)
        return;
    // The snapshot reads the id, so marking it before the session opens keeps
    // the painted title off the frame that lands under the editor.
    m_titleEditingClipId = clip.id;
    scheduleSnapshot();
    // Remember the offset the band was anchored at, so a later viewport change
    // can tell a moved content from a mere host resize.
    m_titleEditOffset = m_viewport.offset();
    const QRect anchor(band.topLeft().toPoint(), band.bottomRight().toPoint());
    m_titleEditor->begin(clip.id, anchor, modelClip->name(), canvasFont());
}

void TrackCanvasItem::finishClipTitleEditing() {
    if (m_titleEditor)
        m_titleEditor->submit();
}

void TrackCanvasItem::cancelClipTitleEditing() {
    if (m_titleEditor)
        m_titleEditor->cancel();
}

int TrackCanvasItem::tickAt(const QPointF &viewportPosition) const {
    return qRound(m_viewport.sceneXToTick(m_viewport.viewportToScene(viewportPosition).x()));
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

void TrackCanvasItem::beginClipDrag(const ClipSnapshot &clip, const QMouseEvent *event) {
    Track *track = nullptr;
    const auto modelClip = appModel->findClipById(clip.id, track);
    if (!modelClip || !track)
        return;
    const auto physicalScene = m_viewport.viewportToScene(event->position()) * deviceScale();
    const auto relativeX = physicalScene.x() - clip.modelPhysicalRect.left();
    const auto tolerance = EditorPointer::resizeTolerance() * deviceScale();
    const auto edge =
        EditorResizeUtils::horizontalEdgeAt(relativeX, clip.modelPhysicalRect.width(), tolerance);
    auto gesture = ClipSelectionDrag::Gesture::Move;
    if (edge == EditorResizeUtils::HorizontalEdge::Left) {
        gesture = ClipSelectionDrag::Gesture::ResizeLeft;
        m_dragMode = DragMode::ResizeLeft;
    } else if (edge == EditorResizeUtils::HorizontalEdge::Right) {
        gesture = ClipSelectionDrag::Gesture::ResizeRight;
        m_dragMode = DragMode::ResizeRight;
    } else {
        m_dragMode = DragMode::Move;
    }

    m_dragAnchorId = clip.id;
    m_dragTrackIndex = appModel->tracks().indexOf(track);
    QList<ClipSelectionDrag::ClipState> states;
    captureSelectionStates(states);
    ClipSelectionDrag::Session::Environment environment;
    // One row past the last track: dragging a clip there creates that track.
    environment.rowCount = static_cast<int>(appModel->tracks().size()) + 1;
    environment.timeline = &appModel->timeline();
    environment.gridStepAt = [this](const int tick) { return snapStep(tick); };
    const auto pressScene = m_viewport.viewportToScene(event->position());
    m_dragSession.begin(gesture, m_dragAnchorId, states, environment,
                        m_viewport.sceneXToTick(pressScene.x()), m_dragTrackIndex);
    m_dragMoved = false;
    m_dragModifiers = event->modifiers();
    m_copyDrag = false;
    m_modifierWatcher->setEnabled(true);
    clearDragPlacements();

    auto clipIds = appStatus->selectedClips.get();
    if (clipIds.isEmpty())
        clipIds.append(clip.id);
    m_dragSessionId =
        editSessionManager->beginTransaction(AppStatus::EditObjectType::Clip, clip.id, clipIds);
    appStatus->currentEditObject = AppStatus::EditObjectType::Clip;
}

void TrackCanvasItem::updateDrag(const QPointF &position, const Qt::KeyboardModifiers modifiers) {
    if (!m_dragSession.active())
        return;
    m_lastPointerPosition = position;
    m_dragModifiers = modifiers;
    const auto scene = m_viewport.viewportToScene(position);
    // Ctrl turns a move into a copy, the way the office suites do it: the
    // selection stays where it is and a duplicate follows the pointer. Resizing
    // has no duplicate form, so the flag only follows move gestures.
    const auto copyDrag = m_dragSession.gesture() == ClipSelectionDrag::Gesture::Move &&
                          modifiers.testFlag(Qt::ControlModifier);
    // A pointer above the lanes keeps the last row it was over, so the block
    // stops at the track range instead of jumping to the opposite end. Below
    // the last track the virtual append row is a real target: the block may
    // enter it, and the commit creates that track. A copy has no row to create,
    // so it stops at the last real track instead.
    auto trackIndex = dragRowAt(position);
    if (copyDrag && trackIndex >= appModel->tracks().size())
        trackIndex = static_cast<int>(appModel->tracks().size()) - 1;
    if (trackIndex >= 0)
        m_dragTrackIndex = trackIndex;
    // Alt suspends snapping for the gesture, so the two modifiers combine: a
    // Ctrl drag parks the copies on unsnapped positions while Alt is held.
    const auto copyRowLimit =
        copyDrag ? static_cast<int>(appModel->tracks().size()) : -1;
    if (!m_dragSession.update(m_viewport.sceneXToTick(scene.x()), m_dragTrackIndex,
                              modifiers.testFlag(Qt::AltModifier), copyRowLimit))
        return;
    setCopyDrag(copyDrag);
    applyDragPlacements(m_dragSession.placements());
    m_dragMoved = m_dragSession.moved();
    scheduleSnapshot();
}

void TrackCanvasItem::setCopyDrag(const bool copy) {
    if (m_copyDrag == copy)
        return;
    m_copyDrag = copy;
    // The originals are back on their model geometry and the anchor track keeps
    // the colour it started on until the copies actually land.
    if (copy)
        restoreAnchorTrackColor();
    scheduleSnapshot();
}

bool TrackCanvasItem::selectDuplicatedClips(const QList<ClipGeometryEdit> &edits,
                                            const QList<int> &copies) {
    if (copies.isEmpty())
        return false;
    // The anchor's copy keeps the bottom panel on what the gesture created.
    auto anchorIndex = -1;
    for (qsizetype index = 0; index < edits.size() && index < copies.size(); ++index) {
        if (edits.at(index).clipId == m_dragAnchorId) {
            anchorIndex = static_cast<int>(index);
            break;
        }
    }
    const auto anchorCopy = anchorIndex >= 0 ? copies.at(anchorIndex) : copies.constFirst();
    syncSelection(copies, anchorIndex >= 0 ? edits.at(anchorIndex).trackIndex : -1);
    trackController->setActiveClip(anchorCopy);
    return true;
}

QList<int> TrackCanvasItem::orderedClipIds() const {
    QList<int> ids;
    for (const auto *track : appModel->tracks())
        for (const auto *clip : track->clips())
            ids.append(clip->id());
    return ids;
}

void TrackCanvasItem::captureSelectionStates(QList<ClipSelectionDrag::ClipState> &states) const {
    const auto &tracks = appModel->tracks();
    for (const auto *track : tracks) {
        const auto trackIndex = static_cast<int>(tracks.indexOf(track));
        for (const auto *clip : track->clips()) {
            if (!appStatus->selectedClips.get().contains(clip->id()))
                continue;

            ClipSelectionDrag::ClipState state;
            state.clipId = clip->id();
            state.trackIndex = trackIndex;
            state.properties = Clip::ClipCommonProperties(*clip);
            if (const auto *singing = qobject_cast<const SingingClip *>(clip)) {
                state.lengthResizable = true;
                state.contentLength = ClipResizeUtils::furthestContentEnd(
                    singing->notes().begin(), singing->notes().end(), AppGlobal::ticksPerWholeNote,
                    [](const Note *note) { return note->localStart() + note->length(); });
            }
            if (const auto *audio = qobject_cast<const AudioClip *>(clip);
                audio && audio->hasRealTimeAnchor()) {
                // The planner re-projects the millisecond truth, so it has to carry it.
                state.realTimeAnchored = true;
                state.properties.trimStartMs = audio->trimStartMs();
                state.properties.playLengthMs = audio->playLengthMs();
                state.properties.materialLengthMs = audio->materialLengthMs();
            }
            states.append(state);
        }
    }
}

void TrackCanvasItem::applyDragPlacements(const QList<ClipSelectionDrag::Placement> &placements) {
    m_placements.clear();
    for (const auto &placement : placements)
        m_placements.insert(placement.clipId, placement);
    // A copy gesture leaves every clip on its own track, so the anchor keeps the
    // track colour it started on.
    if (m_copyDrag)
        return;
    for (const auto &placement : placements) {
        if (placement.clipId != m_dragAnchorId)
            continue;
        previewAnchorTrackColor(placement.trackIndex);
        break;
    }
}

void TrackCanvasItem::clearDragPlacements() {
    m_placements.clear();
}

void TrackCanvasItem::previewAnchorTrackColor(const int trackIndex) const {
    if (trackIndex < 0 || trackIndex >= appModel->tracks().size())
        return;
    editorViewController->previewActiveClipTrackColor(
        appModel->tracks().at(trackIndex)->colorIndex());
}

void TrackCanvasItem::restoreAnchorTrackColor() const {
    for (const auto &original : m_dragSession.originals()) {
        if (original.clipId != m_dragAnchorId)
            continue;
        previewAnchorTrackColor(original.trackIndex);
        return;
    }
}

int TrackCanvasItem::nudgeStep() const {
    const auto &selected = appStatus->selectedClips.get();
    auto tick = 0;
    if (!selected.isEmpty()) {
        if (const auto *clip = appModel->findClipById(selected.constFirst()))
            tick = clip->start() + clip->clipStart();
    }
    return snapStep(tick);
}

void TrackCanvasItem::nudgeSelection(const int deltaTicks, const int deltaTracks) const {
    if (deltaTicks == 0 && deltaTracks == 0)
        return;
    trackController->nudgeSelectedClips(deltaTicks, deltaTracks);
}

void TrackCanvasItem::commitDrag() {
    const auto committed = m_dragSession.active() && m_dragMoved;
    const auto copyDrag = committed && m_copyDrag;
    auto selectionAssigned = false;
    if (committed) {
        const auto placements = m_dragSession.placements();
        QList<ClipGeometryEdit> edits;
        edits.reserve(placements.size());
        for (const auto &placement : placements)
            edits.append({placement.clipId, placement.trackIndex, placement.properties});
        if (!edits.isEmpty()) {
            if (copyDrag) {
                // One command for the whole gesture: the copies land together
                // and one undo takes them back.
                const auto copies = trackController->onDuplicateClips(edits);
                if (copies.size() == edits.size()) {
                    // Duplicating a selection replaces it with the copies it
                    // produced, so the next gesture grabs the new clips.
                    selectionAssigned = selectDuplicatedClips(edits, copies);
                } else {
                    syncSelection(appStatus->selectedClips.get());
                }
            } else if (m_dragSession.gesture() == ClipSelectionDrag::Gesture::Move) {
                trackController->onMoveClips(edits);
            } else {
                trackController->onResizeClips(edits);
            }
        }
        // The committed track colour stays on the bottom panel: the active clip now lives there.
    } else {
        restoreAnchorTrackColor();
    }
    finishDragSession(committed ? EditSessionEndReason::Commit : EditSessionEndReason::Discard);
    if (selectionAssigned) {
        m_selectionModel.cancelPress();
    } else {
        // A plain click on a clip that was already part of the selection collapses it to that clip,
        // matching how notes and parameter anchors behave.
        const auto collapsed =
            m_selectionModel.release(appStatus->selectedClips.get(), committed);
        if (collapsed != appStatus->selectedClips.get())
            syncSelection(collapsed);
    }
    m_copyDrag = false;
    m_modifierWatcher->setEnabled(false);
    clearDragPlacements();
    m_dragSession.reset();
    m_dragMode = DragMode::None;
    m_dragMoved = false;
    m_dragAnchorId = -1;
    m_dragTrackIndex = -1;
    disarmDragAutoScroll();
    setSceneLengthExtension(0);
    scheduleSnapshot();
}

void TrackCanvasItem::discardDrag() {
    restoreAnchorTrackColor();
    finishDragSession(EditSessionEndReason::Discard);
    m_selectionModel.cancelPress();
    m_copyDrag = false;
    m_modifierWatcher->setEnabled(false);
    clearDragPlacements();
    m_dragSession.reset();
    m_dragMode = DragMode::None;
    m_dragMoved = false;
    m_dragAnchorId = -1;
    m_dragTrackIndex = -1;
    disarmDragAutoScroll();
    setSceneLengthExtension(0);
    scheduleSnapshot();
}

void TrackCanvasItem::finishDragSession(const EditSessionEndReason reason) {
    if (m_dragSessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == m_dragSessionId) {
        editSessionManager->endTransaction(m_dragSessionId, reason);
    }
    m_dragSessionId = 0;
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

bool TrackCanvasItem::updateClipSelection(const ClipSnapshot &clip,
                                          const Qt::KeyboardModifiers modifiers) {
    const auto result = m_selectionModel.press(appStatus->selectedClips.get(), orderedClipIds(),
                                               clip.id, modifiers);
    const auto targetSelected = result.targetSelected;
    syncSelection(result.selection, targetSelected ? clip.trackIndex : -1);
    if (!targetSelected)
        return false;
    // A Ctrl press that only deselects on release must not move the active clip.
    if (!result.deselectOnRelease)
        trackController->setActiveClip(clip.id);
    return true;
}

void TrackCanvasItem::syncSelection(const QList<int> &ids, const int preferredTrack) {
    trackController->selectClipsAndTrack(ids, preferredTrack);
    // Keep the range anchor in step with the platform selection. Clearing the selection through the
    // blank canvas has to drop the anchor too, otherwise a later Shift click ranges from a clip
    // that is not selected any more.
    m_selectionModel.synchronize(ids);
}

void TrackCanvasItem::updateCursor(const QPointF &position) {
    const auto clip = hitTest(position);
    if (!clip) {
        unsetCursor();
        return;
    }
    const auto physical = m_viewport.viewportToScene(position).x() * deviceScale();
    const auto relative = physical - clip->modelPhysicalRect.left();
    const auto tolerance = EditorPointer::resizeTolerance() * deviceScale();
    const auto edge =
        EditorResizeUtils::horizontalEdgeAt(relative, clip->modelPhysicalRect.width(), tolerance);
    setCursor(edge == EditorResizeUtils::HorizontalEdge::None ? Qt::ArrowCursor
                                                              : Qt::SizeHorCursor);
}

void TrackCanvasItem::setAutoPageTurn(const bool enabled) {
    m_autoTurnPage = enabled;
    if (enabled)
        handleAutoPageTurn(true);
}

void TrackCanvasItem::handleAutoPageTurn(const bool justEnabled) {
    if (!m_autoTurnPage || !m_autoPageTurnAvailable || m_edgeAutoScroller.isRunning() ||
        appStatus->currentEditObject != AppStatus::EditObjectType::None) {
        return;
    }

    if (const auto page = AutoPageTurnUtils::nextPageStart(startTick(), endTick(),
                                                           m_playbackPosition, justEnabled)) {
        m_wheelController->stop();
        m_viewport.setStartTick(*page);
    }
}

void TrackCanvasItem::updateAutoPageTurnAvailability() {
    const bool available =
        AutoPageTurnUtils::isPageDurationAvailable(appModel->timeline(), startTick(), endTick());
    if (m_autoPageTurnAvailable != available) {
        m_autoPageTurnAvailable = available;
        emit autoPageTurnAvailabilityChanged(available);
    }
}

Clip::ClipCommonProperties TrackCanvasItem::previewOrModelProperties(const Clip *clip) const {
    // A copy gesture leaves the originals on their model geometry: only the
    // ghosts follow the pointer.
    if (m_copyDrag)
        return Clip::ClipCommonProperties(*clip);
    const auto placement = m_placements.constFind(clip->id());
    if (placement != m_placements.cend())
        return placement->properties;
    return Clip::ClipCommonProperties(*clip);
}

QColor TrackCanvasItem::barLineColor() const {
    return m_barLineColor;
}

QColor TrackCanvasItem::backgroundColor() const {
    return m_backgroundColor;
}

void TrackCanvasItem::setBackgroundColor(const QColor &color) {
    m_backgroundColor = color;
    scheduleSnapshot();
}

void TrackCanvasItem::setBarLineColor(const QColor &color) {
    m_barLineColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::beatLineColor() const {
    return m_beatLineColor;
}

void TrackCanvasItem::setBeatLineColor(const QColor &color) {
    m_beatLineColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::commonLineColor() const {
    return m_commonLineColor;
}

void TrackCanvasItem::setCommonLineColor(const QColor &color) {
    m_commonLineColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::playPosIndicatorColor() const {
    return m_playPosIndicatorColor;
}

void TrackCanvasItem::setPlayPosIndicatorColor(const QColor &color) {
    m_playPosIndicatorColor = color;
    requestFrame();
}

QColor TrackCanvasItem::lastPlayPosIndicatorColor() const {
    return m_lastPlayPosIndicatorColor;
}

void TrackCanvasItem::setLastPlayPosIndicatorColor(const QColor &color) {
    m_lastPlayPosIndicatorColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::selectedTrackColor() const {
    return m_selectedTrackColor;
}

void TrackCanvasItem::setSelectedTrackColor(const QColor &color) {
    m_selectedTrackColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::clipSelectedBorderColor() const {
    return m_clipSelectedBorderColor;
}

void TrackCanvasItem::setClipSelectedBorderColor(const QColor &color) {
    m_clipSelectedBorderColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::rubberBandBorderColor() const {
    return m_rubberBandBorderColor;
}

void TrackCanvasItem::setRubberBandBorderColor(const QColor &color) {
    m_rubberBandBorderColor = color;
    scheduleSnapshot();
}

QColor TrackCanvasItem::rubberBandFillColor() const {
    return m_rubberBandFillColor;
}

void TrackCanvasItem::setRubberBandFillColor(const QColor &color) {
    m_rubberBandFillColor = color;
    scheduleSnapshot();
}
