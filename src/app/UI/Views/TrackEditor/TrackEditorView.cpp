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
#include <lite/GUI/Controls/LevelMeter.h>
#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include "UI/Controls/LevelMeterManager.h"
#include "AppContext.h"
#include "UI/Views/Common/TimelineView.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QSignalBlocker>
#include <lite/GUI/Controls/OverlaySplitter.h>

#include <QSplitter>
#include <QVBoxLayout>

#include <cmath>

TrackEditorView::TrackEditorView(QWidget *parent) : PanelView(AppGlobal::TracksEditor, parent) {
    trackController->setParentWidget(this);
    setAttribute(Qt::WA_StyledBackground);
    setObjectName("TracksView");
    m_contextMenuController = new TrackEditorContextMenuController(this);

    m_trackListView = new TrackListView;

    m_canvas = new TracksRhiWidget;
    m_canvas->setLeftMarginPx(TracksEditorGlobal::trackViewLeftMargin);
    m_canvas->setSceneLength(appStatus->projectEditableLength);
    const auto initialStartTick = m_canvas->startTick();
    const auto initialEndTick = m_canvas->endTick();

    m_timeline = new TimelineView;
    m_timeline->setObjectName("tracksTimelineView");
    m_timeline->setTimeRange(initialStartTick, initialEndTick);
    m_timeline->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_timeline->setQuantize(128);
    m_timeline->setFixedHeight(TracksEditorGlobal::trackViewHeaderHeight);
    m_timeline->setCanEditLoop(true); // Enable loop editing in track editor

    m_tempoLane = new TempoLaneView;
    m_tempoLane->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    m_tempoLane->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_tempoLane->setQuantize(128);
    m_tempoLane->setTimeRange(initialStartTick, initialEndTick);

    m_tempoLaneHeader = new InfoLaneHeaderView;
    m_tempoLaneHeader->setObjectName("tempoLaneHeaderView");
    m_tempoLaneHeader->setTitle(tr("Tempo"));
    m_tempoLaneHeader->setFixedHeight(TracksEditorGlobal::infoLaneHeight);

    m_timeSignatureLane = new TimeSignatureLaneView;
    m_timeSignatureLane->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    m_timeSignatureLane->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_timeSignatureLane->setQuantize(128);
    m_timeSignatureLane->setTimeRange(initialStartTick, initialEndTick);

    m_timeSignatureLaneHeader = new InfoLaneHeaderView;
    m_timeSignatureLaneHeader->setObjectName("timeSignatureLaneHeaderView");
    m_timeSignatureLaneHeader->setTitle(tr("Time Signature"));
    m_timeSignatureLaneHeader->setFixedHeight(TracksEditorGlobal::infoLaneHeight);

    m_timeLane = new TimeAxisLaneView;
    m_timeLane->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    m_timeLane->setPixelsPerQuarterNote(TracksEditorGlobal::pixelsPerQuarterNote);
    m_timeLane->setQuantize(128);
    m_timeLane->setTimeRange(initialStartTick, initialEndTick);

    m_timeLaneHeader = new InfoLaneHeaderView;
    m_timeLaneHeader->setObjectName("timeLaneHeaderView");
    m_timeLaneHeader->setTitle(tr("Time (s)"));
    m_timeLaneHeader->setFixedHeight(TracksEditorGlobal::infoLaneHeight);
    // The seconds axis starts hidden; the tempo and time signature lanes stay
    // visible. Each window keeps its own toggle, like those two lanes.
    m_timeLane->setVisible(false);
    m_timeLaneHeader->setVisible(false);

    const auto trackListHeader = new TrackListHeaderView;
    const auto trackListArea = new TrackAreaView(m_trackListView);
    auto *trackCanvasArea = new TrackAreaView(m_canvas);

    const auto trackListPanelLayout = new QVBoxLayout;
    trackListPanelLayout->setContentsMargins({});
    trackListPanelLayout->setSpacing(0);
    trackListPanelLayout->addWidget(trackListHeader);
    trackListPanelLayout->addWidget(m_timeLaneHeader);
    trackListPanelLayout->addWidget(m_tempoLaneHeader);
    trackListPanelLayout->addWidget(m_timeSignatureLaneHeader);
    trackListPanelLayout->addWidget(trackListArea);

    const auto trackTimelineAndViewLayout = new QVBoxLayout;
    trackTimelineAndViewLayout->setContentsMargins({});
    trackTimelineAndViewLayout->setSpacing(0);
    trackTimelineAndViewLayout->addWidget(m_timeline);
    trackTimelineAndViewLayout->addWidget(m_timeLane);
    trackTimelineAndViewLayout->addWidget(m_tempoLane);
    trackTimelineAndViewLayout->addWidget(m_timeSignatureLane);
    trackTimelineAndViewLayout->addWidget(trackCanvasArea);

    auto *trackListPanel = new QWidget;
    trackListPanel->setObjectName("trackListPanel");
    trackListPanel->setLayout(trackListPanelLayout);
    trackListPanel->setMinimumWidth(200);
    trackListPanel->setMaximumWidth(600);

    auto *trackTimelineAndView = new QWidget;
    trackTimelineAndView->setLayout(trackTimelineAndViewLayout);

    m_splitter = new OverlaySplitter(Qt::Horizontal);
    m_splitter->setObjectName("trackSplitter");
    m_splitter->setChildrenCollapsible(false);
    m_splitter->addWidget(trackListPanel);
    m_splitter->addWidget(trackTimelineAndView);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({TracksEditorGlobal::trackListWidth, 1});

    const auto mainLayout = new QHBoxLayout;
    mainLayout->setSpacing(0);
    mainLayout->addWidget(m_splitter);
    mainLayout->setContentsMargins({1, 1, 1, 1});

    setLayout(mainLayout);
    setPanelActive(true);
    editorViewController->registerPanel(this);
    editorViewController->registerInteractionArea(this, AppGlobal::TracksEditor,
                                                  EditorInteraction::Target::Tracks);

    connect(m_trackListView, &QListWidget::currentRowChanged, this,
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
    connect(trackListHeader, &TrackListHeaderView::tempoLaneToggled, this,
            [this](const bool visible) {
                m_tempoLaneHeader->setVisible(visible);
                m_tempoLane->setVisible(visible);
            });
    connect(trackListHeader, &TrackListHeaderView::timeSignatureLaneToggled, this,
            [this](const bool visible) {
                m_timeSignatureLaneHeader->setVisible(visible);
                m_timeSignatureLane->setVisible(visible);
            });
    connect(trackListHeader, &TrackListHeaderView::timeLaneToggled, this,
            [this](const bool visible) {
                m_timeLaneHeader->setVisible(visible);
                m_timeLane->setVisible(visible);
            });
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            &TrackEditorView::onPositionChanged);
    connect(playbackController, &PlaybackController::lastPositionChanged, this,
            &TrackEditorView::onLastPositionChanged);
    connect(appModel, &AppModel::modelChanged, this, &TrackEditorView::onModelChanged);
    connect(appModel, &AppModel::trackChanged, this, &TrackEditorView::onTrackChanged);
    connect(appModel, &AppModel::trackMoved, this, &TrackEditorView::onTrackMoved);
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
    editorViewController->unregisterInteractionArea(this);
    editorViewController->unregisterPanel(this);
}

void TrackEditorView::connectCanvas() {
    connect(m_canvas, &TracksRhiWidget::contextMenuRequested, this,
            [this](const TrackEditorMenuContext &context) {
                m_contextMenuController->showMenu(context, m_canvas);
            });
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
        m_trackListView->verticalScrollBar()->setValue(qRound(value));
        m_syncingVerticalScroll = false;
    });
    connect(m_trackListView->verticalScrollBar(), &QScrollBar::valueChanged, m_canvas,
            [this, view = m_canvas](const int value) {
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
    for (auto i = m_rows.count() - 1; i >= 0; i--) {
        const auto track = m_rows.at(i).track;
        onTrackRemoved(track, i);
    }
    int index = 0;
    for (const auto track : appModel->tracks()) {
        onTrackInserted(track, index);
        index++;
    }
    emit trackCountChanged(m_rows.count());
}

void TrackEditorView::onTrackChanged(const AppModel::TrackChangeType type, const qsizetype index,
                                     Track *track) {
    if (type == AppModel::Insert)
        onTrackInserted(track, index);
    else if (type == AppModel::Remove)
        onTrackRemoved(track, index);
    emit trackCountChanged(m_rows.count());
}

void TrackEditorView::onTrackMoved(const qsizetype from, const qsizetype to) {
    const auto count = m_rows.size();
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
    m_rows.move(from, to);

    const auto firstChangedIndex = qMin(from, to);
    const auto lastChangedIndex = qMax(from, to);
    for (auto i = firstChangedIndex; i <= lastChangedIndex; ++i)
        m_rows.at(i).control->setTrackIndex(i + 1);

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
    int previousHeightSum = 0;
    // The append-slot placeholder row is excluded from the track loop and
    // sized separately below.
    const auto trackCount = m_trackListView->trackCount();
    for (int i = 0; i < trackCount; i++) {
        // adjust track item height
        const auto item = m_trackListView->item(i);
        const int height =
            qRound((i + 1) * TracksEditorGlobal::trackHeight * sy - previousHeightSum);
        item->setSizeHint(QSize(0, height));

        // hide pan and gain slider when sy is too small
        const auto widget = m_rows.at(i).control;
        widget->setNarrowMode(sy < TracksEditorGlobal::narrowModeScaleY);
        previousHeightSum += height;
    }
    // Keep the append slot one track height tall, aligned with the canvas
    m_trackListView->setAppendSlotHeight(qRound(TracksEditorGlobal::trackHeight * sy));
}

void TrackEditorView::setSelectedTrackIndex(const int trackIndex) const {
    if (appStatus->selectedTrackIndex != trackIndex)
        trackController->setSelectedTrackIndex(trackIndex);
    else
        syncSelectedTrackToList(trackIndex);
}

void TrackEditorView::syncSelectedTrackToList(const int trackIndex) const {
    const QSignalBlocker blocker(m_trackListView);
    if (trackIndex >= 0 && trackIndex < m_trackListView->trackCount()) {
        m_trackListView->setCurrentRow(trackIndex);
    } else {
        m_trackListView->setCurrentItem(nullptr);
        m_trackListView->clearSelection();
    }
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

    connect(dsTrack, &Track::propertyChanged, this, [this] { onTrackPropertyChanged(); });
    connect(dsTrack, &Track::clipChanged, this, &TrackEditorView::onClipChanged);
    auto newTrackItem = new QListWidgetItem;
    const auto controlView = new TrackControlView(newTrackItem, dsTrack);
    controlView->setTrackNameOverlayParent(m_trackListView->viewport());
    connect(m_canvas, &TracksRhiWidget::scaleChanged, controlView,
            &TrackControlView::finishTrackNameEditing);
    connect(m_canvas, &TracksRhiWidget::visibleRectChanged, controlView,
            &TrackControlView::finishTrackNameEditing);
    connect(m_canvas, &TracksRhiWidget::sizeChanged, controlView,
            &TrackControlView::finishTrackNameEditing);
    connect(m_trackListView->verticalScrollBar(), &QScrollBar::valueChanged, controlView,
            &TrackControlView::finishTrackNameEditing);
    newTrackItem->setSizeHint(
        QSize(0, static_cast<int>(TracksEditorGlobal::trackHeight * m_canvas->scaleY())));
    controlView->setTrackIndex(trackIndex + 1);
    controlView->setNarrowMode(m_canvas->scaleY() < TracksEditorGlobal::narrowModeScaleY);
    m_trackListView->insertItem(trackIndex, newTrackItem);
    m_trackListView->setItemWidget(newTrackItem, controlView);

    auto meter = controlView->levelMeter();
    auto mgr = AppContext::instance<LevelMeterManager>();
    auto vm = mgr ? mgr->viewModelAt(trackIndex) : nullptr;
    meter->bindTo(vm);
    if (vm)
        connect(meter, &LevelMeter::clipResetRequested, vm, &LevelMeterViewModel::resetClip);

    connect(controlView, &TrackControlView::insertNewTrackTriggered, this, [newTrackItem, this] {
        const auto i = m_trackListView->row(newTrackItem);
        trackController->onInsertNewTrack(i + 1); // insert after current track
    });
    connect(controlView, &TrackControlView::removeTrackTriggered, this,
            &TrackEditorView::onRemoveTrackTriggered);
    m_rows.insert(trackIndex, {dsTrack, controlView});
    for (auto i = trackIndex + 1; i < m_rows.count(); ++i)
        m_rows.at(i).control->setTrackIndex(i + 1);

    // An insertion before the selected row moves the same logical track down by one row.
    if (previousSelectedTrackIndex >= 0 &&
        static_cast<int>(trackIndex) <= previousSelectedTrackIndex)
        setSelectedTrackIndex(previousSelectedTrackIndex + 1);
    else
        syncSelectedTrackToList(previousSelectedTrackIndex);
}

void TrackEditorView::onTrackPropertyChanged() const {
    const auto tracksModel = appModel->tracks();
    for (int i = 0; i < m_rows.count(); i++) {
        const auto widget = m_rows.at(i).control;
        const auto track = tracksModel.at(i);
        widget->setName(track->name());
        widget->setControl(track->control());
        widget->updateTrackColor();
    }
    m_canvas->scheduleSnapshot();
}

void TrackEditorView::onTrackRemoved(const Track *dsTrack, const qsizetype index) {
    // A removed track takes its clips with it, and the per-clip removal signal
    // never fires for them: close any rename in flight first.
    m_canvas->finishClipTitleEditing();
    // Ignore QListWidget's transient current-row changes while rows are being removed.
    const auto previousSelectedTrackIndex = static_cast<int>(appStatus->selectedTrackIndex);
    const QSignalBlocker listBlocker(m_trackListView);

    disconnect(dsTrack, nullptr, this, nullptr);
    const auto item = m_trackListView->takeItem(index);
    m_trackListView->removeItemWidget(item);
    delete item;
    m_rows.removeAt(index);
    for (auto i = index; i < m_rows.count(); ++i)
        m_rows.at(i).control->setTrackIndex(i + 1);
    // Removing a row before the selection shifts it up; removing the selected row selects its
    // neighbor.
    const auto removedTrackIndex = static_cast<int>(index);
    auto selectedTrackIndex = previousSelectedTrackIndex;
    if (previousSelectedTrackIndex > removedTrackIndex)
        selectedTrackIndex = previousSelectedTrackIndex - 1;
    else if (previousSelectedTrackIndex == removedTrackIndex)
        selectedTrackIndex = m_rows.isEmpty()
                                 ? -1
                                 : qMin(removedTrackIndex, m_rows.count() - 1);

    setSelectedTrackIndex(selectedTrackIndex);
}
