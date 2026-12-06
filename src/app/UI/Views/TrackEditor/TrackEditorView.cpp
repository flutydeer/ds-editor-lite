#include "TrackEditorView.h"

#include "TrackCanvasItem.h"
#include "TrackControlView.h"
#include "TrackEditorContextMenuController.h"
#include "TrackListHeaderView.h"
#include "TrackListView.h"
#include "TrackSeparatorItem.h"
#include "Controller/EditorViewController.h"
#include "Controller/PlaybackController.h"
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "InfoLane/InfoLaneActions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Import/DocumentImportController.h"
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include "UI/Controls/LevelMeterManager.h"
#include "UI/Controls/SplitterHighlightItem.h"
#include "AppContext.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Views/Common/EditorCanvasDiagnostics.h"
#include "UI/Views/Common/TimelineItem.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QSignalBlocker>
#include <lite/GUI/Theme/ThemeManager.h>

#include <cmath>
#include <functional>
#include <utility>

namespace {
    constexpr int sidebarMinimumWidth = 200;
    constexpr int sidebarMaximumWidth = 600;
    constexpr int panelInset = 1;
    constexpr int splitterHitWidth = 9;
    constexpr int defaultHeaderHeight =
        TracksEditorGlobal::trackViewHeaderHeight + 2 * TracksEditorGlobal::infoLaneHeight;

    class TrackSplitterHandle final : public QQuickItem {
    public:
        explicit TrackSplitterHandle(QQuickItem *parent) : QQuickItem(parent) {
            setCursor(Qt::SplitHCursor);
            setAcceptedMouseButtons(Qt::LeftButton);
            setAcceptHoverEvents(true);
            setKeepMouseGrab(true);
            setZ(2);
        }

        std::function<void(qreal)> moveSplitter;

    private:
        void geometryChange(const QRectF &next, const QRectF &previous) override {
            QQuickItem::geometryChange(next, previous);
            m_highlight.setX(splitterHitWidth / 2 - 1);
            m_highlight.setSize({2, next.height()});
        }

        void hoverEnterEvent(QHoverEvent *) override {
            m_hovered = true;
            updateHighlight();
        }

        void hoverLeaveEvent(QHoverEvent *) override {
            m_hovered = false;
            updateHighlight();
        }

        void mousePressEvent(QMouseEvent *event) override {
            m_pressOffset = parentItem()->mapFromScene(event->scenePosition()).x() - x();
            m_pressed = true;
            updateHighlight();
            event->accept();
        }

        void mouseMoveEvent(QMouseEvent *event) override {
            moveSplitter(parentItem()->mapFromScene(event->scenePosition()).x() - m_pressOffset +
                         splitterHitWidth / 2);
            event->accept();
        }

        void mouseReleaseEvent(QMouseEvent *event) override {
            m_hovered = contains(event->position());
            mouseUngrabEvent();
            event->accept();
        }

        void mouseUngrabEvent() override {
            m_pressed = false;
            updateHighlight();
        }

        void updateHighlight() { m_highlight.setHighlighted(m_hovered || m_pressed); }

        SplitterHighlightItem m_highlight{this};
        qreal m_pressOffset = 0;
        bool m_hovered = false;
        bool m_pressed = false;
    };
}

class TrackEditorPresentation final : public QQuickPaintedItem {
public:
    explicit TrackEditorPresentation(TrackEditorView *owner) {
        QObject::setParent(owner);
        setObjectName(QStringLiteral("trackEditorPresentation"));
        setFlag(ItemIsFocusScope);
        setClip(true);
        setAntialiasing(true);
        m_columnDivider.setPlacement(TrackSeparatorItem::Splitter);
        m_columnDivider.setZ(1);
        m_bodyDivider.setZ(1);
    }

    void setLayout(qreal split, qreal bodyTop, bool active, const ThemeManager &theme) {
        m_panel = theme.semanticColor(QStringLiteral("surface.panel"));
        m_border = theme.semanticColor(active ? QStringLiteral("border.strong")
                                              : QStringLiteral("border.subtle"));
        const auto dividerColor = theme.semanticColor(QStringLiteral("border.subtle"));
        const auto placeDivider = [&](TrackSeparatorItem &divider, const QRectF &geometry) {
            divider.setPosition(geometry.topLeft());
            divider.setSize(geometry.size());
            divider.setRasterOrigin(quickItemWindowOrigin(divider));
            divider.setColor(dividerColor);
        };
        placeDivider(m_columnDivider,
                     {split - 1, panelInset, 1, qMax<qreal>(0, height() - 2 * panelInset)});
        placeDivider(m_bodyDivider,
                     {panelInset, bodyTop, qMax<qreal>(0, width() - 2 * panelInset), 1});
        splitter.setPosition({split - splitterHitWidth / 2, panelInset});
        splitter.setSize({splitterHitWidth, qMax<qreal>(0, height() - 2 * panelInset)});
        update();
    }

    TrackSplitterHandle splitter{this};

private:
    void paint(QPainter *painter) override {
        painter->setPen(Qt::NoPen);
        painter->setBrush(m_panel);
        painter->drawRoundedRect(boundingRect(), 6, 6);
        painter->setPen(QPen(m_border, 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(boundingRect().adjusted(0.5, 0.5, -0.5, -0.5), 5.5, 5.5);
    }

    TrackSeparatorItem m_columnDivider{this};
    TrackSeparatorItem m_bodyDivider{this};
    QColor m_panel;
    QColor m_border;
};

TrackEditorView::TrackEditorView(QObject *parent)
    : PanelView(AppGlobal::TracksEditor, parent), m_quickContent(new TrackEditorPresentation(this)),
      m_quickSidebarWidth(TracksEditorGlobal::trackListWidth) {
    setObjectName("TracksView");
    connect(m_quickContent, &QQuickItem::windowChanged, trackController,
            &TrackController::setPresentationWindow);
    m_contextMenuController = new TrackEditorContextMenuController(this);

    m_trackListView = new TrackListView(this);

    m_canvas = new TrackCanvasItem(m_quickContent);
    m_canvas->setObjectName(QStringLiteral("tracksCanvas"));
    bindEditorCanvasDiagnostics(*m_canvas, QStringLiteral("TracksRhi"));
    m_canvas->setLeftMarginPx(TracksEditorGlobal::trackViewLeftMargin);
    m_canvas->setSceneLength(appStatus->projectEditableLength);
    const auto initialStartTick = m_canvas->startTick();
    const auto initialEndTick = m_canvas->endTick();

    m_timeline = new TimelineItem(m_quickContent);
    m_timeline->setObjectName("tracksTimelineView");
    m_timeline->setTimeRange(initialStartTick, initialEndTick);
    m_timeline->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_timeline->setQuantize(128);
    m_timeline->setCanEditLoop(true); // Enable loop editing in track editor
    m_timeline->setBackgroundProvider([ruler = m_timeline] {
        const auto dpr = ruler->window()->effectiveDevicePixelRatio();
        QImage image((ruler->size() * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto w = ruler->width();
        const auto r = qMin<qreal>(6, qMin(w, ruler->height()));
        QPainterPath path;
        path.moveTo(0, 0);
        path.lineTo(w - r, 0);
        path.arcTo(w - 2 * r, 0, 2 * r, 2 * r, 90, -90);
        path.lineTo(w, ruler->height());
        path.lineTo(0, ruler->height());
        path.closeSubpath();
        painter.fillPath(path, ThemeManager::instance()->semanticColor(QStringLiteral("timeline.background")));
        return image;
    });

    const auto createLane = [&](InfoLaneItem::Kind kind, const QString &name) {
        auto *lane = new InfoLaneItem(kind, m_quickContent);
        lane->setObjectName(name);
        if (kind != InfoLaneItem::Kind::Header) {
            lane->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
            lane->setQuantize(128);
            lane->setTimeRange(initialStartTick, initialEndTick);
            bindInfoLaneActions(*lane, kind);
        }
        return lane;
    };
    m_tempoLane = createLane(InfoLaneItem::Kind::Tempo, QStringLiteral("tempoLaneView"));
    m_timeSignatureLane =
        createLane(InfoLaneItem::Kind::TimeSignature, QStringLiteral("timeSignatureLaneView"));
    m_timeLane = createLane(InfoLaneItem::Kind::Seconds, QStringLiteral("timeAxisLaneView"));
    m_tempoLaneHeader = createLane(InfoLaneItem::Kind::Header, QStringLiteral("tempoLaneHeaderView"));
    m_timeSignatureLaneHeader =
        createLane(InfoLaneItem::Kind::Header, QStringLiteral("timeSignatureLaneHeaderView"));
    m_timeLaneHeader = createLane(InfoLaneItem::Kind::Header, QStringLiteral("timeLaneHeaderView"));
    retranslateHeaders();
    auto &engine = sharedEditorQmlEngine();
    connect(&engine, &EditorQmlEngine::languageChanged, this, &TrackEditorView::retranslateHeaders);
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this, [this] {
        const auto font = QGuiApplication::font();
        m_canvas->setCanvasFont(font);
        for (auto *lane : {m_timeLane, m_tempoLane, m_timeSignatureLane, m_timeLaneHeader,
                           m_tempoLaneHeader, m_timeSignatureLaneHeader}) {
            lane->setLaneFont(font);
        }
    });
    m_trackListHeader = new TrackListHeaderView(this);
    m_trackListHeader->rootObject()->setParentItem(m_quickContent);
    m_trackListView->rootObject()->setParentItem(m_quickContent);
    setPanelActive(true);
    editorViewController->registerPanel(this);
    editorViewController->registerInteractionArea(this, AppGlobal::TracksEditor,
                                                  EditorInteraction::Target::Tracks);

    connect(m_trackListView, &TrackListView::currentRowChanged, this,
            &TrackEditorView::setSelectedTrackIndex);
    connect(appStatus, &AppStatus::selectedTrackIndexChanged, this,
            &TrackEditorView::syncSelectedTrackToList);
    connectCanvas();
    connect(appStatus, &AppStatus::trackAutoPageTurnEnabledChanged, m_canvas,
            &TrackCanvasItem::setAutoPageTurn);
    connect(
        editorViewController, &EditorViewController::editCommandRequested, this,
        [this](const EditorInteraction::Target target, const EditorInteraction::Command command) {
            if (target == EditorInteraction::Target::Tracks)
                executeEditCommand(command);
        });
    connect(m_trackListHeader, &TrackListHeaderView::tempoLaneToggled, this,
            &TrackEditorView::layoutQuickPresentation);
    connect(m_trackListHeader, &TrackListHeaderView::timeSignatureLaneToggled, this,
            &TrackEditorView::layoutQuickPresentation);
    connect(m_trackListHeader, &TrackListHeaderView::timeLaneToggled, this,
            &TrackEditorView::layoutQuickPresentation);
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            &TrackEditorView::onPositionChanged);
    connect(playbackController, &PlaybackController::lastPositionChanged, this,
            &TrackEditorView::onLastPositionChanged);
    connect(appModel, &AppModel::modelChanged, this, &TrackEditorView::onModelChanged);
    connect(appModel, &AppModel::trackChanged, this, &TrackEditorView::onTrackChanged);
    connect(appModel, &AppModel::trackMoved, this, &TrackEditorView::onTrackMoved);
    m_quickContent->splitter.moveSplitter = [this](qreal x) {
        m_quickSidebarWidth =
            qBound<qreal>(sidebarMinimumWidth, x - panelInset, sidebarMaximumWidth);
        layoutQuickPresentation();
    };
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TrackEditorView::layoutQuickPresentation);
}

QQuickItem *TrackEditorView::quickContent() const {
    return m_quickContent;
}

std::array<TrackEditorView::HeaderRow, 4> TrackEditorView::headerRows() const {
    return {{{m_trackListHeader->rootObject(), m_timeline, TracksEditorGlobal::trackViewHeaderHeight, true},
             {m_timeLaneHeader, m_timeLane, TracksEditorGlobal::infoLaneHeight,
              m_trackListHeader->timeLaneVisible()},
             {m_tempoLaneHeader, m_tempoLane, TracksEditorGlobal::infoLaneHeight,
              m_trackListHeader->tempoLaneVisible()},
             {m_timeSignatureLaneHeader, m_timeSignatureLane, TracksEditorGlobal::infoLaneHeight,
              m_trackListHeader->timeSignatureLaneVisible()}}};
}

void TrackEditorView::attachQuickPresentation(QQuickItem *slot) {
    if (slot == m_quickContent->parentItem())
        return;

    for (const auto &connection : std::as_const(m_quickSlotConnections))
        disconnect(connection);
    m_quickSlotConnections.clear();
    m_quickContent->setParentItem(slot);
    if (!slot)
        return;

    const auto resize = [this, slot] {
        m_quickContent->setSize(slot->size());
        layoutQuickPresentation();
    };
    m_quickSlotConnections = {connect(slot, &QQuickItem::widthChanged, this, resize),
                              connect(slot, &QQuickItem::heightChanged, this, resize),
                              connect(slot, &QQuickItem::xChanged, this, resize),
                              connect(slot, &QQuickItem::yChanged, this, resize)};
    resize();
}

bool TrackEditorView::panelVisible() const {
    return quickItemWindowVisible(m_quickContent);
}

QSize TrackEditorView::sizeHint() const {
    // Keep the workspace allocation independent of the current lane toggles.
    return m_trackListView->sizeHint() +
           QSize(2 * panelInset, defaultHeaderHeight + 2 * panelInset);
}

QSize TrackEditorView::minimumSizeHint() const {
    return {sidebarMinimumWidth + 2 * panelInset, defaultHeaderHeight + 2 * panelInset};
}

void TrackEditorView::layoutQuickPresentation() {
    if (!m_quickContent->parentItem())
        return;
    const auto width = qMax<qreal>(0, m_quickContent->width() - 2 * panelInset);
    const auto height = qMax<qreal>(0, m_quickContent->height() - 2 * panelInset);
    const auto leftWidth = qMin(m_quickSidebarWidth, width);
    const auto rightWidth = width - leftWidth;
    const auto right = panelInset + leftWidth;
    const auto place = [](QQuickItem *item, qreal x, qreal y, qreal w, qreal h, bool visible) {
        item->setPosition({x, y});
        item->setSize({w, h});
        item->setVisible(visible);
    };
    qreal row = panelInset;
    for (const auto &header : headerRows()) {
        place(header.sidebar, panelInset, row, leftWidth, header.height, header.visible);
        place(header.timeline, right, row, rightWidth, header.height, header.visible);
        if (header.visible)
            row += header.height;
    }
    const auto bodyHeight = qMax<qreal>(0, height - (row - panelInset));
    place(m_trackListView->rootObject(), panelInset, row, leftWidth, bodyHeight, true);
    place(m_canvas, right, row, rightWidth, bodyHeight, true);
    for (auto *item : {m_trackListView->rootObject(), m_trackListHeader->rootObject()}) {
        item->setProperty("windowOrigin", quickItemWindowOrigin(*item));
    }
    for (auto *lane : {m_timeLane, m_tempoLane, m_timeSignatureLane, m_timeLaneHeader,
                       m_tempoLaneHeader, m_timeSignatureLaneHeader}) {
        lane->syncRasterPhase();
    }
    m_quickContent->setLayout(right, row, panelActive(), *ThemeManager::instance());
}

void TrackEditorView::executeEditCommand(const EditorInteraction::Command command) const {
    switch (command) {
        case EditorInteraction::Command::Cut:
            m_contextMenuController->cutSelection();
            break;
        case EditorInteraction::Command::Copy:
            m_contextMenuController->copySelection();
            break;
        case EditorInteraction::Command::Paste:
            m_contextMenuController->pasteSelection();
            break;
        case EditorInteraction::Command::SelectAll:
            m_contextMenuController->selectAll();
            break;
        case EditorInteraction::Command::DeleteSelection:
            m_contextMenuController->deleteSelection();
            break;
    }
}

TrackEditorView::~TrackEditorView() {
    // Hiding the sidebar normally submits its edit. Destruction must not change the document.
    m_trackListView->trackModel()->cancelEditing();
    m_quickContent->setVisible(false);
    attachQuickPresentation(nullptr);
    editorViewController->unregisterInteractionArea(this);
    editorViewController->unregisterPanel(this);
}

void TrackEditorView::connectCanvas() {
    connect(m_canvas, &TrackCanvasItem::contextMenuRequested, this,
            [this](const TrackEditorMenuContext &context) {
                m_contextMenuController->showMenu(context, m_canvas, m_canvas);
            });
    auto *rows = m_trackListView->trackModel();
    connect(m_canvas, &TrackCanvasItem::visibleRectChanged, rows, &TrackListModel::finishEditing);
    connect(m_canvas, &TrackCanvasItem::sizeChanged, rows, &TrackListModel::finishEditing);
    connect(m_canvas, &TrackCanvasItem::scaleChanged, this, &TrackEditorView::onViewScaleChanged);
    connect(m_canvas, &TrackCanvasItem::timeRangeChanged, m_timeline, &TimelineItem::setTimeRange);
    connect(m_timeline, &TimelineItem::wheelHorScale, m_canvas, &TrackCanvasItem::onWheelHorScale);
    for (auto *lane : {m_tempoLane, m_timeSignatureLane, m_timeLane}) {
        connect(m_canvas, &TrackCanvasItem::timeRangeChanged, lane, &InfoLaneItem::setTimeRange);
        connect(lane, &InfoLaneItem::wheelHorScale, m_canvas, &TrackCanvasItem::onWheelHorScale);
        connect(lane, &InfoLaneItem::wheelVerScale, m_canvas, &TrackCanvasItem::onWheelVerScale);
        connect(lane, &InfoLaneItem::wheelHorScroll, m_canvas, &TrackCanvasItem::onWheelHorScroll);
        connect(lane, &InfoLaneItem::wheelVerScroll, m_canvas, &TrackCanvasItem::onWheelVerScroll);
    }
    connect(m_trackListView, &TrackListView::wheelVerScale, m_canvas,
            &TrackCanvasItem::onWheelVerScale);
    connect(m_trackListView, &TrackListView::wheelVerScroll, m_canvas,
            &TrackCanvasItem::onWheelVerScroll);
    connect(m_canvas, &TrackCanvasItem::verticalOffsetChanged, this, [this](const double value) {
        if (m_syncingVerticalScroll)
            return;
        m_syncingVerticalScroll = true;
        m_trackListView->setScrollOffset(value);
        m_syncingVerticalScroll = false;
    });
    connect(m_trackListView, &TrackListView::scrollOffsetChanged, m_canvas,
            [this, view = m_canvas](qreal value) {
                if (m_syncingVerticalScroll)
                    return;
                m_syncingVerticalScroll = true;
                view->setVerticalOffset(value);
                m_syncingVerticalScroll = false;
            });
    connect(appStatus, &AppStatus::projectEditableLengthChanged, m_canvas,
            &TrackCanvasItem::setSceneLength);
    connect(m_canvas, &TrackCanvasItem::autoPageTurnAvailabilityChanged, this,
            &TrackEditorView::updateAutoPageTurnButtonView);
    // Canvas drag-and-drop: resolve the drop target and hand the batch over
    // to the shared import controller.
    connect(m_canvas, &TrackCanvasItem::externalDropRequested, this,
            &TrackEditorView::handleExternalDrop);
    m_canvas->setAutoPageTurn(appStatus->trackAutoPageTurnEnabled);
}

void TrackEditorView::handleExternalDrop(const TrackDropSlot &slot, const QList<QUrl> &urls) {
    QStringList paths;
    for (const auto &url : urls) {
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    }
    if (paths.isEmpty())
        return;
    // Snapshot the existing tracks from the drop row to the end. The append
    // slot reports trackIndex == trackCount, which yields an empty snapshot
    // and therefore new tracks for the whole batch.
    FileImportDropTarget target;
    target.audioStartTick = slot.snappedTick;
    for (auto i = slot.trackIndex; i < appModel->tracks().size(); ++i)
        target.existingTrackIds.append(appModel->tracks().at(i)->id());
    documentImportController->requestImport(paths, target);
}

void TrackEditorView::afterSetActive() {
    layoutQuickPresentation();
}

void TrackEditorView::retranslateHeaders() {
    m_tempoLaneHeader->setTitle(tr("Tempo"));
    m_timeSignatureLaneHeader->setTitle(tr("Time Signature"));
    m_timeLaneHeader->setTitle(tr("Time (s)"));
}

TrackPanelViewState TrackEditorView::viewState() const {
    return m_canvas->viewState();
}

bool TrackEditorView::centerAt(double tick, double trackIndex) const {
    return m_canvas->centerAt(tick, trackIndex);
}

bool TrackEditorView::setViewScale(double horizontalScale, double verticalScale) const {
    return m_canvas->setViewScale(horizontalScale, verticalScale);
}

bool TrackEditorView::setViewport(const TrackPanelViewState &state) const {
    if (!std::isfinite(state.centerTick) || state.centerTick < 0.0 ||
        !std::isfinite(state.centerTrackIndex) || state.centerTrackIndex < 0.0 ||
        !std::isfinite(state.horizontalScale) || state.horizontalScale <= 0.0 ||
        !std::isfinite(state.verticalScale) || state.verticalScale <= 0.0) {
        return false;
    }
    const auto previous = viewState();
    if (!setViewScale(state.horizontalScale, state.verticalScale))
        return false;
    if (centerAt(state.centerTick, state.centerTrackIndex))
        return true;
    setViewScale(previous.horizontalScale, previous.verticalScale);
    centerAt(previous.centerTick, previous.centerTrackIndex);
    return false;
}

bool TrackEditorView::focusEditor() {
    if (!quickItemWindowVisible(m_canvas))
        return false;
    m_canvas->forceActiveFocus(Qt::OtherFocusReason);
    return m_canvas->hasActiveFocus();
}

int TrackEditorView::currentGridStep(int atTick) const {
    return m_canvas->snapStep(atTick);
}

HistoryFocusVisibility TrackEditorView::focusVisibility(const HistoryFocus &focus) const {
    return m_canvas->focusVisibility(focus);
}

bool TrackEditorView::revealFocus(const HistoryFocus &focus) const {
    return revealFocus(focus, true);
}

bool TrackEditorView::revealFocus(const HistoryFocus &focus, const bool animated) const {
    return m_canvas->revealFocus(focus, animated);
}

void TrackEditorView::onModelChanged() {
    // The document generation is being replaced, so clip ids may be reused:
    // an open rename must be dropped rather than written into a new clip.
    m_canvas->cancelClipTitleEditing();
    m_trackListView->trackModel()->cancelEditing();
    m_trackListView->trackModel()->cancelReorder();
    for (int row = m_trackListView->trackCount() - 1; row >= 0; --row)
        onTrackRemoved(m_trackListView->trackAt(row)->track(), row);
    int index = 0;
    for (const auto track : appModel->tracks()) {
        onTrackInserted(track, index);
        index++;
    }
    emit trackCountChanged(m_trackListView->trackCount());
}

void TrackEditorView::onTrackChanged(const AppModel::TrackChangeType type, const qsizetype index,
                                     Track *track) {
    if (type == AppModel::Insert)
        onTrackInserted(track, index);
    else if (type == AppModel::Remove)
        onTrackRemoved(track, index);
    emit trackCountChanged(m_trackListView->trackCount());
}

void TrackEditorView::onTrackMoved(const qsizetype from, const qsizetype to) {
    const auto count = m_trackListView->trackCount();
    if (from == to || from < 0 || from >= count || to < 0 || to >= count)
        return;

    // Reordering moves clips between rows exactly like an insertion does.
    m_canvas->finishClipTitleEditing();

    const auto previousSelectedTrackIndex = static_cast<int>(appStatus->selectedTrackIndex);
    const QSignalBlocker listBlocker(m_trackListView);

    // takeItem + insertItem semantics: `to` is the final row index, matching
    // the model after MoveTrackAction. The append-slot placeholder row is
    // never moved.
    if (!m_trackListView->moveTrackRow(static_cast<int>(from), static_cast<int>(to)))
        return;

    auto selectedTrackIndex = previousSelectedTrackIndex;
    if (previousSelectedTrackIndex == from) {
        selectedTrackIndex = static_cast<int>(to);
    } else if (from < to && previousSelectedTrackIndex > from && previousSelectedTrackIndex <= to) {
        selectedTrackIndex = previousSelectedTrackIndex - 1;
    } else if (to < from && previousSelectedTrackIndex >= to && previousSelectedTrackIndex < from) {
        selectedTrackIndex = previousSelectedTrackIndex + 1;
    }
    setSelectedTrackIndex(selectedTrackIndex);
}

void TrackEditorView::onClipChanged(Track::ClipChangeType type) {
    // Removing a clip changes what the canvas is looking at. Submitting is the
    // right answer for an unrelated clip, and for the removed one the commit
    // re-resolves the target, finds nothing and just closes the session.
    if (type == Track::Removed)
        m_canvas->finishClipTitleEditing();
    m_canvas->scheduleSnapshot();
}

void TrackEditorView::onPositionChanged(const double tick) const {
    m_canvas->setPlaybackPosition(tick);
}

void TrackEditorView::onLastPositionChanged(const double tick) const {
    m_canvas->setLastPlaybackPosition(tick);
}

void TrackEditorView::onViewScaleChanged(const qreal sx, const qreal sy) const {
    Q_UNUSED(sx);
    m_trackListView->setRowHeight(TracksEditorGlobal::trackHeight * sy);
}

void TrackEditorView::setSelectedTrackIndex(const int trackIndex) const {
    if (appStatus->selectedTrackIndex != trackIndex)
        trackController->setSelectedTrackIndex(trackIndex);
    else
        syncSelectedTrackToList(trackIndex);
}

void TrackEditorView::syncSelectedTrackToList(const int trackIndex) const {
    const QSignalBlocker blocker(m_trackListView);
    m_trackListView->setCurrentRow(trackIndex);
}

void TrackEditorView::updateAutoPageTurnButtonView(const bool available) {
    appStatus->trackAutoPageTurnAvailable = available;
}

void TrackEditorView::onRemoveTrackTriggered(const int id) {
    trackController->onRemoveTrack(id);
}

void TrackEditorView::onTrackInserted(Track *dsTrack, const qsizetype trackIndex) {
    // Inserting at or above the edited clip shifts it to another row, so the
    // anchor the rename was opened on no longer belongs to it: commit first.
    m_canvas->finishClipTitleEditing();
    // Preserve selection by logical track while row indexes shift.
    const auto previousSelectedTrackIndex = static_cast<int>(appStatus->selectedTrackIndex);
    const QSignalBlocker listBlocker(m_trackListView);

    connect(dsTrack, &Track::propertyChanged, this, [this] { m_canvas->scheduleSnapshot(); });
    connect(dsTrack, &Track::clipChanged, this, &TrackEditorView::onClipChanged);
    auto *model = m_trackListView->trackModel();
    auto *control = new TrackControlView(dsTrack, m_trackListView->rootObject(), model);
    auto *meters = AppContext::instance<LevelMeterManager>();
    control->setLevels(meters ? meters->viewModelAt(trackIndex) : nullptr);
    connect(control, &TrackControlView::insertNewTrackTriggered, this, [this, control] {
        const int row = m_trackListView->trackModel()->indexOf(control);
        if (row >= 0)
            trackController->onInsertNewTrack(row + 1);
    });
    connect(control, &TrackControlView::removeTrackTriggered, this,
            &TrackEditorView::onRemoveTrackTriggered);
    model->insert(trackIndex, control);
    m_trackListView->setRowHeight(TracksEditorGlobal::trackHeight * m_canvas->scaleY());

    // An insertion before the selected row moves the same logical track down by one row.
    if (previousSelectedTrackIndex >= 0 &&
        static_cast<int>(trackIndex) <= previousSelectedTrackIndex)
        setSelectedTrackIndex(previousSelectedTrackIndex + 1);
    else
        syncSelectedTrackToList(previousSelectedTrackIndex);
}

void TrackEditorView::onTrackRemoved(const Track *dsTrack, const qsizetype index) {
    // A removed track takes its clips with it, and the per-clip removal signal
    // never fires for them: close any rename in flight first.
    m_canvas->finishClipTitleEditing();
    // Ignore transient current-row changes while rows are being removed.
    const auto previousSelectedTrackIndex = static_cast<int>(appStatus->selectedTrackIndex);
    const QSignalBlocker listBlocker(m_trackListView);

    if (dsTrack)
        disconnect(dsTrack, nullptr, this, nullptr);
    m_trackListView->trackModel()->remove(index);
    // Removing a row before the selection shifts it up; removing the selected row selects its
    // neighbor.
    const auto removedTrackIndex = static_cast<int>(index);
    auto selectedTrackIndex = previousSelectedTrackIndex;
    if (previousSelectedTrackIndex > removedTrackIndex)
        selectedTrackIndex = previousSelectedTrackIndex - 1;
    else if (previousSelectedTrackIndex == removedTrackIndex)
        selectedTrackIndex = m_trackListView->trackCount() == 0
                                 ? -1
                                 : qMin(removedTrackIndex, m_trackListView->trackCount() - 1);

    setSelectedTrackIndex(selectedTrackIndex);
}
