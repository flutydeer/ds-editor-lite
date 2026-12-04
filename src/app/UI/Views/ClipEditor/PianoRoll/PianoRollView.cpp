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
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Views/Common/TimelineView.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneHeaderView.h"
#include "UI/Views/TrackEditor/InfoLane/TempoLaneView.h"
#include "UI/Views/TrackEditor/InfoLane/TimeAxisLaneView.h"
#include "UI/Views/TrackEditor/InfoLane/TimeSignatureLaneView.h"

#include <lite/GUI/Controls/DividerLine.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QGuiApplication>
#include <QLabel>
#include <QEvent>
#include <QHideEvent>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QRectF>
#include <QSGSimpleRectNode>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

using namespace ClipEditorGlobal;

namespace {
    class ColorItem : public QQuickItem {
    public:
        explicit ColorItem(QQuickItem *parent = nullptr) : QQuickItem(parent) {
            setFlag(ItemHasContents);
        }
        void setColor(const QColor &color) {
            if (m_color == color)
                return;
            m_color = color;
            update();
        }

    private:
        QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *) override {
            auto *rect = static_cast<QSGSimpleRectNode *>(node);
            if (!rect)
                rect = new QSGSimpleRectNode;
            rect->setRect(boundingRect());
            rect->setColor(m_color);
            return rect;
        }

        QColor m_color;
    };

    constexpr int phonemeLaneHeight = 40;
}

struct PianoRollView::QuickPresentation {
    ColorItem *content = new ColorItem;
    QQuickItem *timeline = new QQuickItem(content);
    QQuickItem *keyboard = new QQuickItem(content);
    QQuickItem *canvas = new QQuickItem(content);
    QQuickItem *phonemes = new QQuickItem(content);
    QQuickItem *time = new QQuickItem(content);
    QQuickItem *tempo = new QQuickItem(content);
    QQuickItem *signature = new QQuickItem(content);
    QQuickItem *timeHeader = new QQuickItem(content);
    QQuickItem *tempoHeader = new QQuickItem(content);
    QQuickItem *signatureHeader = new QQuickItem(content);
    ColorItem *divider = new ColorItem(content);
    ScreenLabelRaster *hint = new ScreenLabelRaster(content);
    QPointer<QQuickItem> slot;
    QMetaObject::Connection slotWidth;
    QMetaObject::Connection slotHeight;
    QMetaObject::Connection slotDestroyed;
    bool attached = false;
};

PianoRollView::PianoRollView(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground);
    setMinimumHeight(128);
    editorViewController->registerInteractionArea(this, AppGlobal::ClipEditor,
                                                  EditorInteraction::Target::PianoRoll);
    m_contextMenuController = new PianoRollContextMenuController(this);

    m_canvas = new PianoRollRhiWidget(this);

    m_timelineView = new TimelineView(nullptr, true);
    m_timelineView->setObjectName("pianoRollTimelineView");
    m_timelineView->setTimeRange(startTick(), endTick());
    m_timelineView->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timelineView->setQuantize(appStatus->pianoRollQuantize);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, m_timelineView,
            &TimelineView::setQuantize);
    m_timelineView->setFixedHeight(timelineViewHeight);

    m_tempoLane = new TempoLaneView(nullptr, true);
    m_tempoLane->setFixedHeight(infoLaneHeight);
    m_tempoLane->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_tempoLane->setQuantize(appStatus->pianoRollQuantize);
    m_tempoLane->setTimeRange(startTick(), endTick());
    m_timeSignatureLane = new TimeSignatureLaneView(nullptr, true);
    m_timeSignatureLane->setFixedHeight(infoLaneHeight);
    m_timeSignatureLane->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timeSignatureLane->setQuantize(appStatus->pianoRollQuantize);
    m_timeSignatureLane->setTimeRange(startTick(), endTick());
    m_timeLane = new TimeAxisLaneView(nullptr, true);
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
    m_phonemeView->setFixedHeight(phonemeLaneHeight);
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
    m_tempoLaneHeader = new InfoLaneHeaderView(nullptr, true);
    m_tempoLaneHeader->setObjectName("pianoRollTempoLaneHeader");
    m_tempoLaneHeader->setTitle(tr("Tempo"));
    m_tempoLaneHeader->setTitleMargins(6, 2);
    m_tempoLaneHeader->setFixedHeight(infoLaneHeight);
    m_timeSignatureLaneHeader = new InfoLaneHeaderView(nullptr, true);
    m_timeSignatureLaneHeader->setObjectName("pianoRollTimeSignatureLaneHeader");
    m_timeSignatureLaneHeader->setTitle(tr("Time Sig."));
    m_timeSignatureLaneHeader->setTitleMargins(6, 2);
    m_timeSignatureLaneHeader->setFixedHeight(infoLaneHeight);
    m_timeLaneHeader = new InfoLaneHeaderView(nullptr, true);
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

    m_quick = std::make_unique<QuickPresentation>();
    m_quick->content->setParent(this);
    m_quick->content->setObjectName(QStringLiteral("pianoRollScene"));
    m_quick->content->setFlag(QQuickItem::ItemIsFocusScope);
    m_quick->content->setClip(true);
    m_quick->content->setImplicitHeight(minimumHeight());
    m_quick->timeline->setObjectName(QStringLiteral("pianoRollTimelineSlot"));
    m_quick->keyboard->setObjectName(QStringLiteral("pianoRollKeyboardSlot"));
    m_quick->canvas->setObjectName(QStringLiteral("pianoRollCanvasSlot"));
    m_quick->phonemes->setObjectName(QStringLiteral("pianoRollPhonemeSlot"));
    m_quick->hint->setProperty("horizontalAlignment", QVariant::fromValue(Qt::Alignment(Qt::AlignHCenter)));
    connect(m_quick->content, &QQuickItem::windowChanged, this, &PianoRollView::refreshQuickMenuOwner);
    connect(m_quick->content, &QQuickItem::visibleChanged, this, [this] {
        if (m_quick->attached) {
            layoutQuickPresentation();
            updatePianoRollVisibleRect();
        }
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &PianoRollView::refreshQuickAppearance);
    refreshQuickAppearance();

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
                else if (m_quick->attached || isVisible())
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
    attachQuickPresentation(nullptr);
    editorViewController->unregisterInteractionArea(this);
}

void PianoRollView::attachQuickPresentation(QQuickItem *slot) {
    if (m_quick->attached == (slot != nullptr) && m_quick->slot == slot)
        return;

    disconnect(m_quick->slotWidth);
    disconnect(m_quick->slotHeight);
    disconnect(m_quick->slotDestroyed);
    const bool wasAttached = m_quick->attached;
    m_quick->attached = slot != nullptr;
    m_quick->slot = slot;
    if (slot) {
        m_quick->slotWidth = connect(slot, &QQuickItem::widthChanged, this,
                                     &PianoRollView::layoutQuickPresentation);
        m_quick->slotHeight = connect(slot, &QQuickItem::heightChanged, this,
                                      &PianoRollView::layoutQuickPresentation);
        m_quick->slotDestroyed =
            connect(slot, &QObject::destroyed, this, [this] { attachQuickPresentation(nullptr); });
        layoutQuickPresentation();
    }
    m_quick->content->setParentItem(slot);
    if (wasAttached != m_quick->attached) {
        m_canvas->attachQuickPresentation(slot ? m_quick->canvas : nullptr);
        m_keyboardView->attachQuickPresentation(slot ? m_quick->keyboard : nullptr);
        m_timelineView->attachQuickPresentation(slot ? m_quick->timeline : nullptr);
        m_phonemeView->attachQuickPresentation(slot ? m_quick->phonemes : nullptr);
        m_timeLane->attachQuickPresentation(slot ? m_quick->time : nullptr);
        m_tempoLane->attachQuickPresentation(slot ? m_quick->tempo : nullptr);
        m_timeSignatureLane->attachQuickPresentation(slot ? m_quick->signature : nullptr);
        m_timeLaneHeader->attachQuickPresentation(slot ? m_quick->timeHeader : nullptr);
        m_tempoLaneHeader->attachQuickPresentation(slot ? m_quick->tempoHeader : nullptr);
        m_timeSignatureLaneHeader->attachQuickPresentation(slot ? m_quick->signatureHeader : nullptr);
    }

    updatePresentationVisibility();
    refreshQuickMenuOwner();
    updatePianoRollVisibleRect();
}

QQuickItem *PianoRollView::quickContent() const {
    return m_quick->content;
}

void PianoRollView::layoutQuickPresentation() const {
    if (!m_quick->slot)
        return;
    auto &quick = *m_quick;
    quick.content->setSize(quick.slot->size());
    const qreal width = quick.content->width();
    const qreal height = quick.content->height();
    const qreal keyboardWidth = qMin<qreal>(pianoKeyboardWidth, width);
    const qreal canvasWidth = width - keyboardWidth;
    const auto setGeometry = [](QQuickItem *item, qreal x, qreal y, qreal w, qreal h) {
        item->setPosition({x, y});
        item->setSize({w, h});
    };
    setGeometry(quick.timeline, keyboardWidth, 0, canvasWidth, timelineViewHeight);
    qreal top = timelineViewHeight;
    const auto layoutLane = [&](QQuickItem *lane, QQuickItem *header) {
        if (lane->isVisible()) {
            setGeometry(header, 0, top, keyboardWidth, infoLaneHeight);
            setGeometry(lane, keyboardWidth, top, canvasWidth, infoLaneHeight);
            top += infoLaneHeight;
        }
    };
    layoutLane(quick.time, quick.timeHeader);
    layoutLane(quick.tempo, quick.tempoHeader);
    layoutLane(quick.signature, quick.signatureHeader);
    if (quick.divider->isVisible()) {
        setGeometry(quick.divider, 0, top, width, 1);
        ++top;
    }
    const auto canvasHeight = qMax<qreal>(0, height - top - phonemeLaneHeight);
    setGeometry(quick.keyboard, 0, top, keyboardWidth, canvasHeight);
    setGeometry(quick.canvas, keyboardWidth, top, canvasWidth, canvasHeight);
    setGeometry(quick.phonemes, keyboardWidth, top + canvasHeight, canvasWidth, phonemeLaneHeight);
    const auto hintHeight = quick.hint->implicitHeight();
    setGeometry(quick.hint, 0, (height - hintHeight) / 2, width, hintHeight);
}

void PianoRollView::refreshQuickAppearance() const {
    const auto *theme = ThemeManager::instance();
    const auto background = theme->semanticColor(QStringLiteral("piano.roll.background"));
    m_quick->content->setColor(background.isValid() ? background : palette().window().color());
    m_quick->divider->setColor(theme->semanticColor(QStringLiteral("border.subtle")));
    m_quick->hint->setProperty("text", m_lbTip->text());
    m_quick->hint->setProperty("labelFont", font());
    m_quick->hint->setProperty("color",
                               theme->semanticColor(QStringLiteral("control.foreground.disabled")));
    layoutQuickPresentation();
}

void PianoRollView::refreshQuickMenuOwner() {
    auto *scene = m_quick->attached ? m_quick->content->window() : nullptr;
    auto *display = scene ? QQuickRenderControl::renderWindowFor(scene) : nullptr;
    if (auto *owner = display && display->handle() ? QWidget::find(display->winId()) : nullptr)
        m_contextMenuController->setOwner(owner);
    else
        m_contextMenuController->setOwner(this);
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
                m_contextMenuController->showMenu(context, m_clip, m_canvas->quickCanvas(),
                                                  m_canvas, m_canvas);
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

    updatePresentationVisibility();

    if (clip)
        updatePianoRollVisibleRect();
}

void PianoRollView::updatePresentationVisibility() const {
    const bool widgetClip = m_clip && !m_quick->attached;
    m_timelineView->setVisible(widgetClip);
    m_canvas->setVisible(widgetClip);
    m_phonemeView->setVisible(widgetClip);
    m_keyboardView->setVisible(widgetClip);
    m_lbTip->setVisible(!m_clip && !m_quick->attached);
    const bool quickClip = m_clip && m_quick->attached;
    m_quick->timeline->setVisible(quickClip);
    m_quick->canvas->setVisible(quickClip);
    m_quick->phonemes->setVisible(quickClip);
    m_quick->keyboard->setVisible(quickClip);
    m_quick->hint->setVisible(!quickClip);
    updateInfoLanesVisibility();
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
    if (m_quick->attached) {
        auto *canvas = m_canvas->quickCanvas();
        if (!m_clip || !canvas->window() || !canvas->isVisible())
            return false;
        canvas->forceActiveFocus(Qt::OtherFocusReason);
        return hasEditorFocus();
    }
    if (!m_clip || !m_canvas->isVisibleTo(window()))
        return false;
    m_canvas->setFocus(Qt::OtherFocusReason);
    // A closing Quick popup can leave the application's widget focus stale.
    const auto *focused = qobject_cast<QWidget *>(QGuiApplication::focusObject());
    return focused == m_canvas || m_canvas->isAncestorOf(focused);
}

bool PianoRollView::hasEditorFocus() const {
    if (m_quick->attached) {
        const auto *canvas = m_canvas->quickCanvas();
        const auto *window = canvas->window();
        auto *focus = window ? window->activeFocusItem() : nullptr;
        return focus && (focus == canvas || canvas->isAncestorOf(focus));
    }
    const auto *focused = qobject_cast<QWidget *>(QGuiApplication::focusObject());
    return focused && (focused == this || isAncestorOf(focused));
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
    if (!m_clip || (m_quick->attached && (!m_quick->content->window() ||
                                         !m_quick->content->isVisible() ||
                                         m_quick->canvas->size().isEmpty()))) {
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
    if (m_quick && (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange))
        refreshQuickAppearance();
}

void PianoRollView::hideEvent(QHideEvent *event) {
    // 钢琴卷帘不可见（底部面板折叠 / 切换页面）时，轨道侧叠加层随之失效
    if (!m_quick->attached)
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
    auto &quick = *m_quick;
    m_tempoLane->setVisible(tempoVisible && !quick.attached);
    m_timeSignatureLane->setVisible(timeSignatureVisible && !quick.attached);
    m_timeLane->setVisible(timeVisible && !quick.attached);
    m_tempoLaneHeader->setVisible(tempoVisible && !quick.attached);
    m_timeSignatureLaneHeader->setVisible(timeSignatureVisible && !quick.attached);
    m_timeLaneHeader->setVisible(timeVisible && !quick.attached);
    quick.tempo->setVisible(tempoVisible);
    quick.signature->setVisible(timeSignatureVisible);
    quick.time->setVisible(timeVisible);
    quick.tempoHeader->setVisible(tempoVisible);
    quick.signatureHeader->setVisible(timeSignatureVisible);
    quick.timeHeader->setVisible(timeVisible);
    // The divider separates the lane region from the canvas, so it follows the
    // lanes instead of staying visible while all of them are hidden
    const bool anyLaneVisible = tempoVisible || timeSignatureVisible || timeVisible;
    m_laneBottomDivider->setVisible(anyLaneVisible && !quick.attached);
    m_laneBottomDividerLeft->setVisible(anyLaneVisible && !quick.attached);
    quick.divider->setVisible(anyLaneVisible);
    layoutQuickPresentation();
}
