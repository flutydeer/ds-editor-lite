#include "TrackEditorView.h"

#include "TrackAreaView.h"
#include "TrackControlView.h"
#include "TrackEditorContextMenuController.h"
#include "TrackListHeaderView.h"
#include "TrackListView.h"
#include "TracksRhiWidget.h"
#include "Controller/EditorViewController.h"
#include "Controller/PlaybackController.h"
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "InfoLane/InfoLaneHeaderView.h"
#include "InfoLane/TempoLaneView.h"
#include "InfoLane/TimeAxisLaneView.h"
#include "InfoLane/TimeSignatureLaneView.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Import/DocumentImportController.h"
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include "UI/Controls/LevelMeterManager.h"
#include "AppContext.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Views/Common/EditorInputSurface.h"
#include "UI/Views/Common/TimelineView.h"

#include <QApplication>
#include <QDynamicPropertyChangeEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QSGSimpleRectNode>
#include <QSignalBlocker>
#include <lite/GUI/Controls/OverlaySplitter.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QSplitter>
#include <QVBoxLayout>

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
            setKeepMouseGrab(true);
            setZ(1);
        }

        std::function<void(qreal)> moveSplitter;

    private:
        void mousePressEvent(QMouseEvent *event) override {
            m_pressOffset = parentItem()->mapFromScene(event->scenePosition()).x() - x();
            event->accept();
        }

        void mouseMoveEvent(QMouseEvent *event) override {
            moveSplitter(parentItem()->mapFromScene(event->scenePosition()).x() - m_pressOffset +
                         splitterHitWidth / 2);
            event->accept();
        }

        qreal m_pressOffset = 0;
    };

    class TrackPanelDividers final : public QQuickItem {
    public:
        explicit TrackPanelDividers(QQuickItem *parent) : QQuickItem(parent) {
            setFlag(ItemHasContents);
            setZ(1);
        }

        void setLines(qreal split, qreal bodyTop, const QColor &color) {
            m_split = split;
            m_bodyTop = bodyTop;
            m_color = color;
            update();
        }

    private:
        QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *) override {
            if (!node) {
                node = new QSGNode;
                node->appendChildNode(new QSGSimpleRectNode);
                node->appendChildNode(new QSGSimpleRectNode);
            }
            auto *columns = static_cast<QSGSimpleRectNode *>(node->firstChild());
            auto *body = static_cast<QSGSimpleRectNode *>(node->lastChild());
            columns->setRect(m_split, panelInset, 1, qMax<qreal>(0, height() - 2 * panelInset));
            body->setRect(panelInset, m_bodyTop, qMax<qreal>(0, width() - 2 * panelInset), 1);
            columns->setColor(m_color);
            body->setColor(m_color);
            return node;
        }

        qreal m_split = 0;
        qreal m_bodyTop = 0;
        QColor m_color;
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
    }

    void setLayout(qreal split, qreal bodyTop, bool active, const ThemeManager &theme) {
        m_panel = theme.semanticColor(QStringLiteral("surface.panel"));
        m_border = theme.semanticColor(active ? QStringLiteral("border.strong")
                                              : QStringLiteral("border.subtle"));
        m_dividers.setSize(size());
        m_dividers.setLines(split, bodyTop, theme.semanticColor(QStringLiteral("border.subtle")));
        splitter.setPosition({split - splitterHitWidth / 2, panelInset});
        splitter.setSize({splitterHitWidth, qMax<qreal>(0, height() - 2 * panelInset)});
        update();
    }

    TrackSplitterHandle splitter{this};

private:
    void paint(QPainter *painter) override {
        painter->setPen(QPen(m_border, 1));
        painter->setBrush(m_panel);
        painter->drawRoundedRect(boundingRect().adjusted(0.5, 0.5, -0.5, -0.5), 5.5, 5.5);
    }

    TrackPanelDividers m_dividers{this};
    QColor m_panel;
    QColor m_border;
};

TrackEditorView::TrackEditorView(QWidget *parent)
    : PanelView(AppGlobal::TracksEditor, parent), m_quickContent(new TrackEditorPresentation(this)),
      m_quickSidebarWidth(TracksEditorGlobal::trackListWidth) {
    trackController->setParentWidget(this);
    setAttribute(Qt::WA_StyledBackground);
    setObjectName("TracksView");
    m_contextMenuController = new TrackEditorContextMenuController(this);

    m_trackListView = new TrackListView(this);

    m_canvas = new TracksRhiWidget(this);
    m_canvas->setLeftMarginPx(TracksEditorGlobal::trackViewLeftMargin);
    m_canvas->setSceneLength(appStatus->projectEditableLength);
    const auto initialStartTick = m_canvas->startTick();
    const auto initialEndTick = m_canvas->endTick();

    m_timeline = new TimelineView(this);
    m_timeline->setObjectName("tracksTimelineView");
    m_timeline->setTimeRange(initialStartTick, initialEndTick);
    m_timeline->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_timeline->setQuantize(128);
    m_timeline->setFixedHeight(TracksEditorGlobal::trackViewHeaderHeight);
    m_timeline->setCanEditLoop(true); // Enable loop editing in track editor

    m_tempoLane = new TempoLaneView(this);
    m_tempoLane->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    m_tempoLane->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_tempoLane->setQuantize(128);
    m_tempoLane->setTimeRange(initialStartTick, initialEndTick);

    m_tempoLaneHeader = new InfoLaneHeaderView(this);
    m_tempoLaneHeader->setObjectName("tempoLaneHeaderView");
    m_tempoLaneHeader->setTitle(tr("Tempo"));
    m_tempoLaneHeader->setFixedHeight(TracksEditorGlobal::infoLaneHeight);

    m_timeSignatureLane = new TimeSignatureLaneView(this);
    m_timeSignatureLane->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    m_timeSignatureLane->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_timeSignatureLane->setQuantize(128);
    m_timeSignatureLane->setTimeRange(initialStartTick, initialEndTick);

    m_timeSignatureLaneHeader = new InfoLaneHeaderView(this);
    m_timeSignatureLaneHeader->setObjectName("timeSignatureLaneHeaderView");
    m_timeSignatureLaneHeader->setTitle(tr("Time Signature"));
    m_timeSignatureLaneHeader->setFixedHeight(TracksEditorGlobal::infoLaneHeight);

    m_timeLane = new TimeAxisLaneView(this);
    m_timeLane->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    m_timeLane->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_timeLane->setQuantize(128);
    m_timeLane->setTimeRange(initialStartTick, initialEndTick);

    m_timeLaneHeader = new InfoLaneHeaderView(this);
    m_timeLaneHeader->setObjectName("timeLaneHeaderView");
    m_timeLaneHeader->setTitle(tr("Time (s)"));
    m_timeLaneHeader->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    m_trackListHeader = new TrackListHeaderView(this);
    for (auto *view : quickViews())
        view->hide();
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
            &TracksRhiWidget::setAutoPageTurn);
    connect(
        editorViewController, &EditorViewController::editCommandRequested, this,
        [this](const EditorInteraction::Target target, const EditorInteraction::Command command) {
            if (target == EditorInteraction::Target::Tracks)
                executeEditCommand(command);
        });
    connect(m_trackListHeader, &TrackListHeaderView::tempoLaneToggled, this,
            &TrackEditorView::updateLaneVisibility);
    connect(m_trackListHeader, &TrackListHeaderView::timeSignatureLaneToggled, this,
            &TrackEditorView::updateLaneVisibility);
    connect(m_trackListHeader, &TrackListHeaderView::timeLaneToggled, this,
            &TrackEditorView::updateLaneVisibility);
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
    return {{{m_trackListHeader, m_timeline, TracksEditorGlobal::trackViewHeaderHeight, true},
             {m_timeLaneHeader, m_timeLane, TracksEditorGlobal::infoLaneHeight,
              m_trackListHeader->timeLaneVisible()},
             {m_tempoLaneHeader, m_tempoLane, TracksEditorGlobal::infoLaneHeight,
              m_trackListHeader->tempoLaneVisible()},
             {m_timeSignatureLaneHeader, m_timeSignatureLane, TracksEditorGlobal::infoLaneHeight,
              m_trackListHeader->timeSignatureLaneVisible()}}};
}

QList<QQuickWidget *> TrackEditorView::quickViews() const {
    return {m_trackListHeader, m_trackListView,       m_timeline,
            m_timeLaneHeader,  m_tempoLaneHeader,    m_timeSignatureLaneHeader,
            m_timeLane,        m_tempoLane,          m_timeSignatureLane,
            m_canvas};
}

void TrackEditorView::showEvent(QShowEvent *event) {
    PanelView::showEvent(event);
    if (!m_quickAttached && (!m_splitter || m_splitter->isHidden()))
        showStandalonePresentation();
}

void TrackEditorView::showStandalonePresentation() {
    if (!isVisible() || window()->testAttribute(Qt::WA_DontShowOnScreen))
        return;
    if (!m_splitter) {
        auto *sidebar = new QWidget;
        sidebar->setObjectName(QStringLiteral("trackListPanel"));
        sidebar->setMinimumWidth(sidebarMinimumWidth);
        sidebar->setMaximumWidth(sidebarMaximumWidth);
        auto *arrangement = new QWidget;
        auto *sidebarLayout = new QVBoxLayout(sidebar);
        auto *arrangementLayout = new QVBoxLayout(arrangement);
        for (auto *layout : {sidebarLayout, arrangementLayout}) {
            layout->setContentsMargins({});
            layout->setSpacing(0);
        }
        for (const auto &row : headerRows()) {
            sidebarLayout->addWidget(row.sidebar);
            arrangementLayout->addWidget(row.timeline);
        }
        sidebarLayout->addWidget(new TrackAreaView(m_trackListView));
        arrangementLayout->addWidget(new TrackAreaView(m_canvas));

        m_splitter = new OverlaySplitter(Qt::Horizontal);
        m_splitter->setObjectName(QStringLiteral("trackSplitter"));
        m_splitter->setChildrenCollapsible(false);
        m_splitter->addWidget(sidebar);
        m_splitter->addWidget(arrangement);
        m_splitter->setStretchFactor(0, 0);
        m_splitter->setStretchFactor(1, 1);
        connect(m_splitter, &QSplitter::splitterMoved, this, [this](int, int) {
            m_quickSidebarWidth = m_splitter->sizes().first();
        });

        auto *outerLayout = new QHBoxLayout(this);
        outerLayout->setSpacing(0);
        outerLayout->setContentsMargins(panelInset, panelInset, panelInset, panelInset);
        outerLayout->addWidget(m_splitter);
    }

    updateLaneVisibility();
    m_splitter->show();
    layout()->activate();
    const auto sidebarWidth = qRound(m_quickSidebarWidth);
    m_splitter->setSizes({sidebarWidth, qMax(1, m_splitter->width() - sidebarWidth)});
}

void TrackEditorView::updateLaneVisibility() {
    if (m_quickAttached) {
        layoutQuickPresentation();
    } else if (m_splitter) {
        for (const auto &row : headerRows()) {
            row.sidebar->setVisible(row.visible);
            row.timeline->setVisible(row.visible);
        }
    }
}

void TrackEditorView::attachQuickPresentation(QQuickItem *slot) {
    if (slot == m_quickSlot && m_quickAttached == bool(slot))
        return;

    for (const auto &connection : std::as_const(m_quickSlotConnections))
        disconnect(connection);
    m_quickSlotConnections.clear();
    m_quickSlot = slot;
    const bool wasAttached = m_quickAttached;
    m_quickAttached = slot;
    m_quickContent->setParentItem(slot);
    if (slot) {
        const auto resize = [this, slot] {
            m_quickContent->setSize(slot->size());
            layoutQuickPresentation();
        };
        m_quickSlotConnections = {connect(slot, &QQuickItem::widthChanged, this, resize),
                                  connect(slot, &QQuickItem::heightChanged, this, resize),
                                  connect(slot, &QQuickItem::xChanged, this, resize),
                                  connect(slot, &QQuickItem::yChanged, this, resize),
                                  connect(slot, &QObject::destroyed, this, [this] {
                                      attachQuickPresentation(nullptr);
                                  })};
        m_quickContent->setSize(slot->size());
    }
    if (wasAttached == m_quickAttached) {
        layoutQuickPresentation();
        return;
    }

    setAttribute(Qt::WA_TransparentForMouseEvents, m_quickAttached);
    setAttribute(Qt::WA_StyledBackground, !m_quickAttached);
    if (m_quickAttached) {
        if (m_splitter && !m_splitter->isHidden()) {
            m_quickSidebarWidth = m_splitter->sizes().first();
            m_splitter->hide();
        }
        m_trackListView->setQuickPresentationAttached(true);
    }

    for (auto *view : quickViews()) {
        auto *item = view->rootObject();
        if (!item)
            continue;
        if (m_quickAttached) {
            view->ensurePolished();
            view->setResizeMode(QQuickWidget::SizeViewToRootObject);
            item->setParentItem(m_quickContent);
            editorViewController->registerInteractionArea(item, AppGlobal::TracksEditor,
                                                          EditorInteraction::Target::Tracks);
        } else {
            editorViewController->unregisterInteractionArea(item);
            item->setParentItem(view->quickWindow()->contentItem());
            item->setPosition({});
            item->setVisible(true);
            view->setResizeMode(QQuickWidget::SizeRootObjectToView);
        }
    }
    for (auto *lane : {static_cast<InfoLaneView *>(m_tempoLane),
                       static_cast<InfoLaneView *>(m_timeSignatureLane)})
        lane->rootObject()->setAcceptHoverEvents(m_quickAttached);
    if (m_quickAttached) {
        layoutQuickPresentation();
    } else {
        m_trackListView->setQuickPresentationAttached(false);
        showStandalonePresentation();
    }
    m_canvas->setQuickPresentationAttached(m_quickAttached);
}

bool TrackEditorView::panelVisible() const {
    return m_quickAttached ? EditorInputSurface(m_quickContent).isVisible()
                           : PanelView::panelVisible();
}

QSize TrackEditorView::sizeHint() const {
    if (m_splitter && !m_splitter->isHidden())
        return PanelView::sizeHint();
    // Keep the workspace allocation independent of the current lane toggles.
    return m_trackListView->sizeHint() +
           QSize(2 * panelInset, defaultHeaderHeight + 2 * panelInset);
}

QSize TrackEditorView::minimumSizeHint() const {
    if (m_splitter && !m_splitter->isHidden())
        return PanelView::minimumSizeHint();
    return {sidebarMinimumWidth + 2 * panelInset, defaultHeaderHeight + 2 * panelInset};
}

void TrackEditorView::layoutQuickPresentation() {
    if (!m_quickAttached)
        return;
    const auto width = qMax<qreal>(0, m_quickContent->width() - 2 * panelInset);
    const auto height = qMax<qreal>(0, m_quickContent->height() - 2 * panelInset);
    const auto leftWidth = qMin(m_quickSidebarWidth, width);
    const auto rightWidth = width - leftWidth;
    const auto right = panelInset + leftWidth;
    const auto place = [](QQuickWidget *view, qreal x, qreal y, qreal w, qreal h, bool visible) {
        if (auto *item = view->rootObject()) {
            item->setPosition({x, y});
            item->setSize({w, h});
            item->setVisible(visible);
        }
    };
    qreal row = panelInset;
    for (const auto &header : headerRows()) {
        place(header.sidebar, panelInset, row, leftWidth, header.height, header.visible);
        place(header.timeline, right, row, rightWidth, header.height, header.visible);
        if (header.visible)
            row += header.height;
    }
    const auto bodyHeight = qMax<qreal>(0, height - (row - panelInset));
    place(m_trackListView, panelInset, row, leftWidth, bodyHeight, true);
    place(m_canvas, right, row, rightWidth, bodyHeight, true);
    for (auto *item : {m_trackListView->rootObject(), m_trackListHeader->rootObject()}) {
        if (item)
            item->setProperty("windowOrigin", quickItemWindowOrigin(*item));
    }
    const auto renderOffset = quickRenderWindowOffset(*m_quickContent);
    static_cast<TrackCanvasItem *>(m_canvas->rootObject())->setRasterOrigin(renderOffset);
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
    hide();
    attachQuickPresentation(nullptr);
    editorViewController->unregisterInteractionArea(this);
    editorViewController->unregisterPanel(this);
}

void TrackEditorView::connectCanvas() {
    connect(m_canvas, &TracksRhiWidget::contextMenuRequested, this,
            [this](const TrackEditorMenuContext &context) {
                m_contextMenuController->showMenu(context, m_canvas->rootObject(), m_canvas);
            });
    auto *rows = m_trackListView->trackModel();
    connect(m_canvas, &TracksRhiWidget::visibleRectChanged, rows, &TrackListModel::finishEditing);
    connect(m_canvas, &TracksRhiWidget::sizeChanged, rows, &TrackListModel::finishEditing);
    connect(m_canvas, &TracksRhiWidget::scaleChanged, this, &TrackEditorView::onViewScaleChanged);
    connect(m_canvas, &TracksRhiWidget::timeRangeChanged, m_timeline, &TimelineView::setTimeRange);
    connect(m_canvas, &TracksRhiWidget::timeRangeChanged, m_tempoLane,
            &InfoLaneView::setTimeRange);
    connect(m_canvas, &TracksRhiWidget::timeRangeChanged, m_timeSignatureLane,
            &InfoLaneView::setTimeRange);
    connect(m_canvas, &TracksRhiWidget::timeRangeChanged, m_timeLane,
            &InfoLaneView::setTimeRange);
    connect(m_timeline, &TimelineView::wheelHorScale, m_canvas, &TracksRhiWidget::onWheelHorScale);
    connect(m_tempoLane, &InfoLaneView::wheelHorScale, m_canvas,
            &TracksRhiWidget::onWheelHorScale);
    connect(m_tempoLane, &InfoLaneView::wheelVerScale, m_canvas,
            &TracksRhiWidget::onWheelVerScale);
    connect(m_tempoLane, &InfoLaneView::wheelHorScroll, m_canvas,
            &TracksRhiWidget::onWheelHorScroll);
    connect(m_tempoLane, &InfoLaneView::wheelVerScroll, m_canvas,
            &TracksRhiWidget::onWheelVerScroll);
    connect(m_timeSignatureLane, &InfoLaneView::wheelHorScale, m_canvas,
            &TracksRhiWidget::onWheelHorScale);
    connect(m_timeSignatureLane, &InfoLaneView::wheelVerScale, m_canvas,
            &TracksRhiWidget::onWheelVerScale);
    connect(m_timeSignatureLane, &InfoLaneView::wheelHorScroll, m_canvas,
            &TracksRhiWidget::onWheelHorScroll);
    connect(m_timeSignatureLane, &InfoLaneView::wheelVerScroll, m_canvas,
            &TracksRhiWidget::onWheelVerScroll);
    connect(m_timeLane, &InfoLaneView::wheelHorScale, m_canvas,
            &TracksRhiWidget::onWheelHorScale);
    connect(m_timeLane, &InfoLaneView::wheelVerScale, m_canvas,
            &TracksRhiWidget::onWheelVerScale);
    connect(m_timeLane, &InfoLaneView::wheelHorScroll, m_canvas,
            &TracksRhiWidget::onWheelHorScroll);
    connect(m_timeLane, &InfoLaneView::wheelVerScroll, m_canvas,
            &TracksRhiWidget::onWheelVerScroll);
    connect(m_trackListView, &TrackListView::wheelVerScale, m_canvas,
            &TracksRhiWidget::onWheelVerScale);
    connect(m_trackListView, &TrackListView::wheelVerScroll, m_canvas,
            &TracksRhiWidget::onWheelVerScroll);
    connect(m_canvas, &TracksRhiWidget::verticalOffsetChanged, this, [this](const double value) {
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
            &TracksRhiWidget::setSceneLength);
    connect(m_canvas, &TracksRhiWidget::autoPageTurnAvailabilityChanged, this,
            &TrackEditorView::updateAutoPageTurnButtonView);
    // Canvas drag-and-drop: resolve the drop target and hand the batch over
    // to the shared import controller.
    connect(m_canvas, &TracksRhiWidget::externalDropRequested, this,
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

bool TrackEditorView::event(QEvent *event) {
    if (event->type() == QEvent::DynamicPropertyChange &&
        static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "activePanel")
        layoutQuickPresentation();
    return PanelView::event(event);
}

void TrackEditorView::changeEvent(QEvent *event) {
    PanelView::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        m_tempoLaneHeader->setTitle(tr("Tempo"));
        m_timeSignatureLaneHeader->setTitle(tr("Time Signature"));
        m_timeLaneHeader->setTitle(tr("Time (s)"));
    }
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
    if (m_quickAttached) {
        auto *item = m_canvas->rootObject();
        if (!item || !EditorInputSurface(item).isVisible())
            return false;
        for (auto *widget : window()->findChildren<QQuickWidget *>()) {
            if (widget->quickWindow() == item->window()) {
                widget->setFocus(Qt::OtherFocusReason);
                break;
            }
        }
        item->forceActiveFocus(Qt::OtherFocusReason);
        return item->hasActiveFocus();
    }
    if (!m_canvas->isVisibleTo(window()))
        return false;
    m_canvas->setFocus(Qt::OtherFocusReason);
    auto *focused = QApplication::focusWidget();
    return focused == m_canvas || m_canvas->isAncestorOf(focused);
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
    auto *control = new TrackControlView(dsTrack, m_trackListView, model);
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
    // Ignore QListWidget's transient current-row changes while rows are being removed.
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
