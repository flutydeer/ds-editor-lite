#include "PianoRollView.h"
#include <lite/Support/ObjectContext.h>

#include "PianoKeyboardView.h"
#include "PianoRollContextMenuController.h"
#include "PianoRollRhiWidget.h"
#include "PhonemeView.h"
#include "Controller/ClipController.h"
#include "Controller/EditorViewController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Views/Common/TimelineView.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneHeaderView.h"
#include "UI/Views/TrackEditor/InfoLane/TempoLaneView.h"
#include "UI/Views/TrackEditor/InfoLane/TimeAxisLaneView.h"
#include "UI/Views/TrackEditor/InfoLane/TimeSignatureLaneView.h"

#include <lite/GUI/Controls/DividerLine.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QApplication>
#include <QLabel>
#include <QEvent>
#include <QHideEvent>
#include <QRectF>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

using namespace ClipEditorGlobal;

PianoRollView::PianoRollView(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground);
    setMinimumHeight(128);
    editorViewController->registerInteractionArea(this, AppGlobal::ClipEditor,
                                                  EditorInteraction::Target::PianoRoll);
    m_contextMenuController = new PianoRollContextMenuController(this);

    m_canvas = new PianoRollRhiWidget(this);

    m_timelineView = new TimelineView;
    m_timelineView->setObjectName("pianoRollTimelineView");
    m_timelineView->setTimeRange(startTick(), endTick());
    m_timelineView->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timelineView->setQuantize(appStatus->pianoRollQuantize);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, m_timelineView,
            &TimelineView::setQuantize);
    m_timelineView->setFixedHeight(timelineViewHeight);

    m_tempoLane = new TempoLaneView;
    m_tempoLane->setFixedHeight(infoLaneHeight);
    m_tempoLane->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_tempoLane->setQuantize(appStatus->pianoRollQuantize);
    m_tempoLane->setTimeRange(startTick(), endTick());
    m_timeSignatureLane = new TimeSignatureLaneView;
    m_timeSignatureLane->setFixedHeight(infoLaneHeight);
    m_timeSignatureLane->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timeSignatureLane->setQuantize(appStatus->pianoRollQuantize);
    m_timeSignatureLane->setTimeRange(startTick(), endTick());
    m_timeLane = new TimeAxisLaneView;
    m_timeLane->setFixedHeight(infoLaneHeight);
    m_timeLane->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timeLane->setQuantize(appStatus->pianoRollQuantize);
    m_timeLane->setTimeRange(startTick(), endTick());
    // setQuantize lives on ITimelinePainter, so Qt cannot connect it with a
    // lane receiver directly; route both lanes through one lambda instead
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, this, [this](const int quantize) {
        m_tempoLane->setQuantize(quantize);
        m_timeSignatureLane->setQuantize(quantize);
        m_timeLane->setQuantize(quantize);
    });

    m_keyboardView = new PianoKeyboardView;
    m_keyboardView->setKeyRange(topKeyIndex(), bottomKeyIndex());

    m_phonemeView = new PhonemeView;
    m_phonemeView->setTimeRange(startTick(), endTick());
    m_phonemeView->setFixedHeight(40);
    m_phonemeView->setVisible(false);
    connect(m_phonemeView, &PhonemeView::wheelHorScale, this, &PianoRollView::onWheelHorScale);
    connect(m_phonemeView, &PhonemeView::wheelHorScroll, this, &PianoRollView::onWheelHorScroll);

    m_lbTip = new QLabel(tr("Select a singing clip to edit"));
    m_lbTip->setObjectName("lbNullClipTip");
    m_lbTip->setAlignment(Qt::AlignCenter);

    const auto topLeftSpacing = new QWidget();
    topLeftSpacing->setObjectName("pianoRollTopLeftSpacing");
    topLeftSpacing->setMinimumWidth(0);
    topLeftSpacing->setFixedHeight(timelineViewHeight);

    // Keyboard-column cells mirroring the info lane rows; the border-top comes
    // from the shared InfoLaneHeaderView rule so the lane separators keep
    // running across the full width like the track editor
    m_tempoLaneHeader = new InfoLaneHeaderView;
    m_tempoLaneHeader->setObjectName("pianoRollTempoLaneHeader");
    m_tempoLaneHeader->setTitle(tr("Tempo"));
    m_tempoLaneHeader->setTitleMargins(6, 2);
    m_tempoLaneHeader->setFixedHeight(infoLaneHeight);
    m_timeSignatureLaneHeader = new InfoLaneHeaderView;
    m_timeSignatureLaneHeader->setObjectName("pianoRollTimeSignatureLaneHeader");
    m_timeSignatureLaneHeader->setTitle(tr("Time Sig."));
    m_timeSignatureLaneHeader->setTitleMargins(6, 2);
    m_timeSignatureLaneHeader->setFixedHeight(infoLaneHeight);
    m_timeLaneHeader = new InfoLaneHeaderView;
    m_timeLaneHeader->setObjectName("pianoRollTimeLaneHeader");
    m_timeLaneHeader->setTitle(tr("Time (s)"));
    m_timeLaneHeader->setTitleMargins(6, 2);
    m_timeLaneHeader->setFixedHeight(infoLaneHeight);

    // Separator between the lane region and the canvas/keyboard, mirroring the
    // track area's top divider in the track editor; shown only with a lane
    m_laneBottomDivider = new DividerLine(Qt::Horizontal, this);
    m_laneBottomDivider->setObjectName("pianoRollLaneBottomDivider");
    m_laneBottomDivider->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_laneBottomDivider->setLineMargin(0);
    m_laneBottomDivider->setFixedHeight(1);
    m_laneBottomDividerLeft = new DividerLine(Qt::Horizontal, this);
    m_laneBottomDividerLeft->setObjectName("pianoRollLaneBottomDivider");
    m_laneBottomDividerLeft->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_laneBottomDividerLeft->setLineMargin(0);
    m_laneBottomDividerLeft->setFixedHeight(1);

    const auto bottomLeftSpacing = new QWidget();
    bottomLeftSpacing->setObjectName("pianoRollBottomLeftSpacing");
    bottomLeftSpacing->setMinimumWidth(0);
    bottomLeftSpacing->setFixedHeight(m_phonemeView->height());

    const auto pianoKeyboardLayout = new QVBoxLayout;
    pianoKeyboardLayout->setContentsMargins(0, 0, 0, 0);
    pianoKeyboardLayout->setSpacing(0);
    pianoKeyboardLayout->addWidget(topLeftSpacing);
    pianoKeyboardLayout->addWidget(m_timeLaneHeader);
    pianoKeyboardLayout->addWidget(m_tempoLaneHeader);
    pianoKeyboardLayout->addWidget(m_timeSignatureLaneHeader);
    pianoKeyboardLayout->addWidget(m_laneBottomDividerLeft);
    pianoKeyboardLayout->addWidget(m_keyboardView);
    pianoKeyboardLayout->addWidget(bottomLeftSpacing);

    auto *rightLayout = new QVBoxLayout;
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    rightLayout->addWidget(m_timelineView);
    rightLayout->addWidget(m_timeLane);
    rightLayout->addWidget(m_tempoLane);
    rightLayout->addWidget(m_timeSignatureLane);
    rightLayout->addWidget(m_laneBottomDivider);
    rightLayout->addWidget(m_canvas);
    rightLayout->addWidget(m_phonemeView);

    const auto layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(pianoKeyboardLayout);
    layout->addLayout(rightLayout, 1);
    layout->addWidget(m_lbTip, 1);
    setLayout(layout);

    connect(m_timelineView, &TimelineView::wheelHorScale, this, &PianoRollView::onWheelHorScale);
    const auto connectInfoLaneWheel = [this](InfoLaneView *lane) {
        connect(lane, &InfoLaneView::wheelHorScale, this, &PianoRollView::onWheelHorScale);
        connect(lane, &InfoLaneView::wheelHorScroll, this, &PianoRollView::onWheelHorScroll);
        connect(lane, &InfoLaneView::wheelVerScale, m_canvas, &PianoRollRhiWidget::onWheelVerScale);
        connect(lane, &InfoLaneView::wheelVerScroll, m_canvas, &PianoRollRhiWidget::onWheelVerScroll);
    };
    connectInfoLaneWheel(m_tempoLane);
    connectInfoLaneWheel(m_timeSignatureLane);
    connectInfoLaneWheel(m_timeLane);
    connect(m_keyboardView, &PianoKeyboardView::wheelScroll, m_canvas,
            &PianoRollRhiWidget::onWheelVerScale);
    connectCanvas();
    connect(appStatus, &AppStatus::pianoRollAutoPageTurnEnabledChanged, m_canvas,
            &PianoRollRhiWidget::setAutoPageTurn);
    connect(
        editorViewController, &EditorViewController::editCommandRequested, this,
        [this](const EditorInteraction::Target target, const EditorInteraction::Command command) {
            if (target == EditorInteraction::Target::PianoRoll)
                executeEditCommand(command);
        });
    // 底部面板折叠（docked 模式为 splitter 高度归零，不触发 hideEvent）时
    // 使轨道侧叠加层失效；展开且本视图可见时恢复
    connect(appStatus, &AppStatus::bottomPanelCollapseStateChanged, this,
            [this](const bool collapsed) {
                if (collapsed)
                    appStatus->pianoRollVisibleRect = QRectF();
                else if (isVisible())
                    updatePianoRollVisibleRect();
            });
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, this,
                           [this](const AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::All ||
                                   option == AppOptionsGlobal::Appearance)
                                   updateInfoLanesVisibility();
                           });
    updateInfoLanesVisibility();
}

PianoRollView::~PianoRollView() {
    editorViewController->unregisterInteractionArea(this);
}

void PianoRollView::executeEditCommand(const EditorInteraction::Command command) const {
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
            if (m_editMode == EditPitchAnchor) {
                m_canvas->deleteSelectedAnchors();
            } else {
                m_contextMenuController->deleteSelection();
            }
            break;
    }
}

void PianoRollView::connectCanvas() {
    connect(m_canvas, &PianoRollRhiWidget::timeRangeChanged, m_timelineView,
            &TimelineView::setTimeRange);
    connect(m_canvas, &PianoRollRhiWidget::timeRangeChanged, m_phonemeView,
            &PhonemeView::setTimeRange);
    connect(m_canvas, &PianoRollRhiWidget::timeRangeChanged, m_tempoLane,
            &InfoLaneView::setTimeRange);
    connect(m_canvas, &PianoRollRhiWidget::timeRangeChanged, m_timeSignatureLane,
            &InfoLaneView::setTimeRange);
    connect(m_canvas, &PianoRollRhiWidget::timeRangeChanged, m_timeLane,
            &InfoLaneView::setTimeRange);
    connect(m_canvas, &PianoRollRhiWidget::keyRangeChanged, m_keyboardView,
            &PianoKeyboardView::setKeyRange);
    connect(m_canvas, &PianoRollRhiWidget::keyHovered, m_keyboardView,
            &PianoKeyboardView::setHoveredKeyIndex);
    connect(m_canvas, &PianoRollRhiWidget::keyHoverCleared, m_keyboardView,
            [this] { m_keyboardView->setHoveredKeyIndex(-1); });
    connect(m_canvas, &PianoRollRhiWidget::scaleChanged, this, &PianoRollView::scaleChanged);
    connect(m_canvas, &PianoRollRhiWidget::horizontalBarValueChanged, this,
            &PianoRollView::horizontalBarValueChanged);
    connect(m_canvas, &PianoRollRhiWidget::contextMenuRequested, this,
            [this](const PianoRollMenuContext &context) {
                m_contextMenuController->showMenu(context, m_clip, m_canvas, m_canvas);
            });
    connect(m_canvas, &PianoRollRhiWidget::autoPageTurnAvailabilityChanged, this,
            &PianoRollView::updateAutoPageTurnButtonView);
    connect(m_canvas, &PianoRollRhiWidget::timeRangeChanged, this,
            [this](double, double) { updatePianoRollVisibleRect(); });
    connect(m_canvas, &PianoRollRhiWidget::keyRangeChanged, this,
            [this](double, double) { updatePianoRollVisibleRect(); });
    m_canvas->setAutoPageTurn(appStatus->pianoRollAutoPageTurnEnabled);
}

void PianoRollView::setDataContext(SingingClip *clip) const {
    m_clip = clip;
    m_canvas->setDataContext(clip);
    m_phonemeView->setDataContext(clip);
    m_timelineView->setDataContext(clip);

    const bool notNull = clip != nullptr;
    m_timelineView->setVisible(notNull);
    m_canvas->setVisible(notNull);
    m_phonemeView->setVisible(notNull);
    m_keyboardView->setVisible(notNull);
    m_lbTip->setVisible(!notNull);
    updateInfoLanesVisibility();

    if (clip)
        updatePianoRollVisibleRect();
}

void PianoRollView::onEditModeChanged(const PianoRollEditMode mode) const {
    m_editMode = mode;
    editorViewController->syncPianoRollEditMode(mode);
    m_canvas->setEditMode(mode);
    if (EditorViewGlobal::isPitchEditMode(mode))
        clipController->selectNotes({}, true);
}

void PianoRollView::setTrackColorIndex(int index) const {
    m_keyboardView->setTrackColorIndex(index);
    m_phonemeView->setTrackColorIndex(index);
    m_canvas->setTrackColorIndex(index);
}

PianoRollViewState PianoRollView::viewState() const {
    return m_canvas->viewState();
}

bool PianoRollView::centerAt(const double tick, const double keyIndex) const {
    return m_canvas->centerAt(tick, keyIndex);
}

bool PianoRollView::setViewScale(const double horizontalScale, const double verticalScale) const {
    return m_canvas->setViewScale(horizontalScale, verticalScale);
}

bool PianoRollView::setTimeViewport(const double centerTick, const double horizontalScale) const {
    if (!std::isfinite(centerTick) || centerTick < 0.0 || !std::isfinite(horizontalScale) ||
        horizontalScale <= 0.0) {
        return false;
    }
    const auto previous = viewState();
    if (!setViewScale(horizontalScale, previous.verticalScale))
        return false;
    if (centerAt(centerTick, previous.centerKeyIndex))
        return true;
    setViewScale(previous.horizontalScale, previous.verticalScale);
    centerAt(previous.centerTick, previous.centerKeyIndex);
    return false;
}

bool PianoRollView::setPitchViewport(const double centerKeyIndex,
                                     const double verticalScale) const {
    if (!std::isfinite(centerKeyIndex) || centerKeyIndex < 0.0 || centerKeyIndex > 127.0 ||
        !std::isfinite(verticalScale) || verticalScale <= 0.0) {
        return false;
    }
    const auto previous = viewState();
    if (!setViewScale(previous.horizontalScale, verticalScale))
        return false;
    if (centerAt(previous.centerTick, centerKeyIndex))
        return true;
    setViewScale(previous.horizontalScale, previous.verticalScale);
    centerAt(previous.centerTick, previous.centerKeyIndex);
    return false;
}

bool PianoRollView::focusEditor() {
    if (!m_clip || !m_canvas->isVisibleTo(window()))
        return false;
    m_canvas->setFocus(Qt::OtherFocusReason);
    auto *focused = QApplication::focusWidget();
    return focused == m_canvas || m_canvas->isAncestorOf(focused);
}

HistoryFocusVisibility PianoRollView::focusVisibility(const HistoryFocus &focus) const {
    return m_canvas->focusVisibility(focus);
}

bool PianoRollView::revealFocus(const HistoryFocus &focus, const bool animated) const {
    return m_canvas->revealFocus(focus, animated);
}

double PianoRollView::scaleX() const {
    return m_canvas->scaleX();
}

int PianoRollView::horizontalBarValue() const {
    return m_canvas->horizontalBarValue();
}

void PianoRollView::onWheelHorScale(QWheelEvent *event) const {
    m_canvas->onWheelHorScale(event);
}

void PianoRollView::onWheelHorScroll(QWheelEvent *event) const {
    m_canvas->onWheelHorScroll(event);
}

void PianoRollView::setHorizontalBarValue(const int value) const {
    m_canvas->setHorizontalBarValue(value);
}

void PianoRollView::setPlaybackPosition(const double tick) const {
    m_canvas->setPlaybackPosition(tick);
}

void PianoRollView::setLastPlaybackPosition(const double tick) const {
    m_canvas->setLastPlaybackPosition(tick);
}

double PianoRollView::startTick() const {
    return m_canvas->startTick();
}

double PianoRollView::endTick() const {
    return m_canvas->endTick();
}

double PianoRollView::topKeyIndex() const {
    return m_canvas->topKeyIndex();
}

double PianoRollView::bottomKeyIndex() const {
    return m_canvas->bottomKeyIndex();
}

void PianoRollView::updatePianoRollVisibleRect() const {
    if (!m_clip) {
        appStatus->pianoRollVisibleRect = QRectF();
        return;
    }
    const double start = startTick();
    const double end = endTick();
    const double top = topKeyIndex();
    const double bottom = bottomKeyIndex();
    // x 轴存相对 active clip 的局部 tick；轨道侧叠加层用 clip 当前 start() 平移，
    // 拖动 clip（view start 实时变化、model start 未提交）时叠加层随之跟随
    appStatus->pianoRollVisibleRect =
        QRectF(start - m_clip->start(), bottom, end - start, top - bottom);
}

void PianoRollView::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        m_lbTip->setText(tr("Select a singing clip to edit"));
        m_tempoLaneHeader->setTitle(tr("Tempo"));
        m_timeSignatureLaneHeader->setTitle(tr("Time Sig."));
        m_timeLaneHeader->setTitle(tr("Time (s)"));
    }
}

void PianoRollView::hideEvent(QHideEvent *event) {
    // 钢琴卷帘不可见（底部面板折叠 / 切换页面）时，轨道侧叠加层随之失效
    appStatus->pianoRollVisibleRect = QRectF();
    QWidget::hideEvent(event);
}

void PianoRollView::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (appStatus->bottomPanelCollapsed) {
        appStatus->pianoRollVisibleRect = QRectF();
        return;
    }
    updatePianoRollVisibleRect();
}

void PianoRollView::updateAutoPageTurnButtonView(const bool available) {
    appStatus->pianoRollAutoPageTurnAvailable = available;
}

void PianoRollView::updateInfoLanesVisibility() const {
    const auto *option = appOptions->appearance();
    const bool tempoVisible = m_clip != nullptr && option->showTempoLane;
    const bool timeSignatureVisible = m_clip != nullptr && option->showTimeSignatureLane;
    const bool timeVisible = m_clip != nullptr && option->showTimeLane;
    m_tempoLane->setVisible(tempoVisible);
    m_timeSignatureLane->setVisible(timeSignatureVisible);
    m_timeLane->setVisible(timeVisible);
    m_tempoLaneHeader->setVisible(tempoVisible);
    m_timeSignatureLaneHeader->setVisible(timeSignatureVisible);
    m_timeLaneHeader->setVisible(timeVisible);
    // The divider separates the lane region from the canvas, so it follows the
    // lanes instead of staying visible while all of them are hidden
    const bool anyLaneVisible = tempoVisible || timeSignatureVisible || timeVisible;
    m_laneBottomDivider->setVisible(anyLaneVisible);
    m_laneBottomDividerLeft->setVisible(anyLaneVisible);
}
