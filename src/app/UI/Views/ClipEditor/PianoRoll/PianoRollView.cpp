#include "PianoRollView.h"
#include <lite/Support/ObjectContext.h>

#include "PianoKeyboardView.h"
#include "PianoRollCanvasItem.h"
#include "PianoRollContextMenuController.h"
#include "PhonemeItem.h"
#include "Controller/ClipController.h"
#include "Controller/EditorViewController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Views/Common/EditorCanvasDiagnostics.h"
#include "UI/Views/Common/TimelineItem.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneActions.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>

#include <QGuiApplication>
#include <QPointer>
#include <QQuickWindow>
#include <QRectF>
#include <QSGSimpleRectNode>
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
    ColorItem *divider = new ColorItem(content);
    ScreenLabelRaster *hint = new ScreenLabelRaster(content);
    QPointer<QQuickItem> slot;
    QMetaObject::Connection slotWidth, slotHeight, slotDestroyed;
    bool attached = false;
};

PianoRollView::PianoRollView(QObject *parent)
    : QObject(parent), m_quick(std::make_unique<QuickPresentation>()),
      m_canvas(new PianoRollCanvasItem(m_quick->content)),
      m_contextMenuController(new PianoRollContextMenuController(this)),
      m_keyboardView(new PianoRollKeyboardItem(m_quick->content)),
      m_timelineView(new TimelineItem(m_quick->content)),
      m_phonemeView(new PhonemeItem(m_quick->content)),
      m_tempoLane(new InfoLaneItem(InfoLaneItem::Kind::Tempo, m_quick->content)),
      m_timeSignatureLane(new InfoLaneItem(InfoLaneItem::Kind::TimeSignature, m_quick->content)),
      m_timeLane(new InfoLaneItem(InfoLaneItem::Kind::Seconds, m_quick->content)),
      m_tempoLaneHeader(new InfoLaneItem(InfoLaneItem::Kind::Header, m_quick->content)),
      m_timeSignatureLaneHeader(new InfoLaneItem(InfoLaneItem::Kind::Header, m_quick->content)),
      m_timeLaneHeader(new InfoLaneItem(InfoLaneItem::Kind::Header, m_quick->content)) {
    m_quick->content->setParent(this);
    m_quick->content->setObjectName(QStringLiteral("pianoRollScene"));
    m_quick->content->setFlag(QQuickItem::ItemIsFocusScope);
    m_quick->content->setClip(true);
    m_quick->content->setImplicitHeight(minimumHeight());
    m_quick->hint->setProperty("horizontalAlignment",
                               QVariant::fromValue(Qt::Alignment(Qt::AlignHCenter)));
    editorViewController->registerInteractionArea(m_quick->content, AppGlobal::ClipEditor,
                                                  EditorInteraction::Target::PianoRoll);
    bindEditorCanvasDiagnostics(*m_canvas, QStringLiteral("PianoRollRhi"));
    m_canvas->setObjectName(QStringLiteral("pianoRollCanvas"));
    m_canvas->setFocus(true);
    m_canvas->setPresentationEnabled(false);
    m_timelineView->setObjectName(QStringLiteral("pianoRollTimelineView"));
    m_timelineView->setTimeRange(startTick(), endTick());
    m_timelineView->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    m_timelineView->setQuantize(appStatus->pianoRollQuantize);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, m_timelineView,
            &TimelineItem::setQuantize);
    connect(m_timelineView, &TimelineItem::wheelHorScale, this, &PianoRollView::onWheelHorScale);

    m_tempoLane->setObjectName(QStringLiteral("pianoRollTempoLane"));
    m_timeSignatureLane->setObjectName(QStringLiteral("pianoRollTimeSignatureLane"));
    m_timeLane->setObjectName(QStringLiteral("pianoRollTimeLane"));
    bindInfoLaneActions(*m_tempoLane, InfoLaneItem::Kind::Tempo);
    bindInfoLaneActions(*m_timeSignatureLane, InfoLaneItem::Kind::TimeSignature);
    for (auto *lane : {m_tempoLane, m_timeSignatureLane, m_timeLane}) {
        lane->setPixelsPerQuarterNote(pixelsPerQuarterNote);
        lane->setQuantize(appStatus->pianoRollQuantize);
        lane->setTimeRange(startTick(), endTick());
        connect(lane, &InfoLaneItem::wheelHorScale, this, &PianoRollView::onWheelHorScale);
        connect(lane, &InfoLaneItem::wheelHorScroll, this, &PianoRollView::onWheelHorScroll);
        connect(lane, &InfoLaneItem::wheelVerScale, m_canvas, &PianoRollCanvasItem::onWheelVerScale);
        connect(lane, &InfoLaneItem::wheelVerScroll, m_canvas, &PianoRollCanvasItem::onWheelVerScroll);
        connect(appStatus, &AppStatus::pianoRollQuantizeChanged, lane,
                [lane](int quantize) { lane->setQuantize(quantize); });
    }
    m_tempoLaneHeader->setObjectName(QStringLiteral("pianoRollTempoLaneHeader"));
    m_timeSignatureLaneHeader->setObjectName(QStringLiteral("pianoRollTimeSignatureLaneHeader"));
    m_timeLaneHeader->setObjectName(QStringLiteral("pianoRollTimeLaneHeader"));
    for (auto *header : {m_tempoLaneHeader, m_timeSignatureLaneHeader, m_timeLaneHeader})
        header->setTitleMargins(6, 2);

    m_keyboardView->setObjectName(QStringLiteral("pianoRollKeyView"));
    m_keyboardView->setKeyRange(topKeyIndex(), bottomKeyIndex());
    connect(m_keyboardView, &PianoKeyboardItem::wheelScroll, m_canvas, [this](QWheelEvent *event) {
        event->accept();
        m_canvas->onWheelVerScale(event);
    });

    m_phonemeView->setObjectName(QStringLiteral("pianoRollPhonemeLane"));
    m_phonemeView->setTimeRange(startTick(), endTick());
    connect(m_phonemeView, &PhonemeItem::wheelHorScale, this, &PianoRollView::onWheelHorScale);
    connect(m_phonemeView, &PhonemeItem::wheelHorScroll, this, &PianoRollView::onWheelHorScroll);

    connect(m_quick->content, &QQuickItem::visibleChanged, this, [this] {
        layoutQuickPresentation();
        updatePianoRollVisibleRect();
    });
    connect(m_quick->content, &QQuickItem::windowChanged, this, [this] {
        updatePianoRollVisibleRect();
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &PianoRollView::refreshQuickAppearance);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this,
            &PianoRollView::refreshQuickAppearance);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::interfaceFontChanged, this,
            &PianoRollView::refreshQuickAppearance);
    refreshQuickAppearance();

    connectCanvas();
    connect(appStatus, &AppStatus::pianoRollAutoPageTurnEnabledChanged, m_canvas,
            &PianoRollCanvasItem::setAutoPageTurn);
    connect(
        editorViewController, &EditorViewController::editCommandRequested, this,
        [this](EditorInteraction::Target target, EditorInteraction::Command command) {
            if (target == EditorInteraction::Target::PianoRoll)
                executeEditCommand(command);
        });
    connect(appStatus, &AppStatus::bottomPanelCollapseStateChanged, this,
            [this] { updatePianoRollVisibleRect(); });
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, this,
                           [this](AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::All ||
                                   option == AppOptionsGlobal::Appearance)
                                   updateInfoLanesVisibility();
                           });
    updatePresentationVisibility();
}

PianoRollView::~PianoRollView() {
    attachQuickPresentation(nullptr);
    editorViewController->unregisterInteractionArea(m_quick->content);
    disconnect(m_quick->content, nullptr, this, nullptr);
    delete m_quick->content;
}

void PianoRollView::attachQuickPresentation(QQuickItem *slot) {
    auto &quick = *m_quick;
    if (quick.attached == bool(slot) && quick.slot == slot)
        return;
    disconnect(quick.slotWidth);
    disconnect(quick.slotHeight);
    disconnect(quick.slotDestroyed);
    m_phonemeView->cancelDrag();
    m_phonemeView->clearHover();
    m_keyboardView->cancelPointer();
    quick.attached = slot != nullptr;
    quick.slot = slot;
    if (slot) {
        quick.slotWidth = connect(slot, &QQuickItem::widthChanged, this,
                                  &PianoRollView::layoutQuickPresentation);
        quick.slotHeight = connect(slot, &QQuickItem::heightChanged, this,
                                   &PianoRollView::layoutQuickPresentation);
        quick.slotDestroyed =
            connect(slot, &QObject::destroyed, this, [this] { attachQuickPresentation(nullptr); });
        layoutQuickPresentation();
    }
    quick.content->setParentItem(slot);
    m_canvas->setPresentationEnabled(quick.attached);
    updatePresentationVisibility();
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
    setGeometry(m_timelineView, keyboardWidth, 0, canvasWidth, timelineViewHeight);
    qreal top = timelineViewHeight;
    const auto layoutLane = [&](QQuickItem *lane, QQuickItem *header) {
        if (lane->isVisible()) {
            setGeometry(header, 0, top, keyboardWidth, infoLaneHeight);
            setGeometry(lane, keyboardWidth, top, canvasWidth, infoLaneHeight);
            top += infoLaneHeight;
        }
    };
    layoutLane(m_timeLane, m_timeLaneHeader);
    layoutLane(m_tempoLane, m_tempoLaneHeader);
    layoutLane(m_timeSignatureLane, m_timeSignatureLaneHeader);
    if (quick.divider->isVisible()) {
        setGeometry(quick.divider, 0, top, width, 1);
        ++top;
    }
    const auto canvasHeight = qMax<qreal>(0, height - top - phonemeLaneHeight);
    setGeometry(m_keyboardView, 0, top, keyboardWidth, canvasHeight);
    setGeometry(m_canvas, keyboardWidth, top, canvasWidth, canvasHeight);
    setGeometry(m_phonemeView, keyboardWidth, top + canvasHeight, canvasWidth, phonemeLaneHeight);
    const auto hintHeight = quick.hint->implicitHeight();
    setGeometry(quick.hint, 0, (height - hintHeight) / 2, width, hintHeight);
}

void PianoRollView::refreshQuickAppearance() const {
    const auto *theme = ThemeManager::instance();
    const auto background = theme->semanticColor(QStringLiteral("piano.roll.background"));
    m_quick->content->setColor(background.isValid() ? background
                                                   : QGuiApplication::palette().window().color());
    m_quick->divider->setColor(theme->semanticColor(QStringLiteral("border.subtle")));
    m_quick->hint->setProperty("text", tr("Select a singing clip to edit"));
    const auto font = QGuiApplication::font();
    m_quick->hint->setProperty("labelFont", font);
    m_quick->hint->setProperty(
        "color", theme->semanticColor(QStringLiteral("control.foreground.disabled")));
    m_keyboardView->setWhiteKeyColor(theme->semanticColor(QStringLiteral("piano.key.white")));
    m_keyboardView->setBlackKeyColor(theme->semanticColor(QStringLiteral("piano.key.black")));
    m_keyboardView->setDividerColor(theme->semanticColor(QStringLiteral("piano.key.divider")));
    m_keyboardView->setHighlightColor(AppColorPalette::instance()->keyHighlight(m_trackColorIndex));
    m_keyboardView->setKeyboardFont(font);
    m_phonemeView->setLaneFont(font);
    for (auto *lane : {m_timeLane, m_tempoLane, m_timeSignatureLane, m_timeLaneHeader,
                       m_tempoLaneHeader, m_timeSignatureLaneHeader})
        lane->setLaneFont(font);
    m_tempoLaneHeader->setTitle(tr("Tempo"));
    m_timeSignatureLaneHeader->setTitle(tr("Time Sig."));
    m_timeLaneHeader->setTitle(tr("Time (s)"));
    layoutQuickPresentation();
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
    connect(m_canvas, &PianoRollCanvasItem::timeRangeChanged, m_timelineView,
            &TimelineItem::setTimeRange);
    connect(m_canvas, &PianoRollCanvasItem::timeRangeChanged, m_phonemeView,
            &PhonemeItem::setTimeRange);
    connect(m_canvas, &PianoRollCanvasItem::timeRangeChanged, m_tempoLane,
            &InfoLaneItem::setTimeRange);
    connect(m_canvas, &PianoRollCanvasItem::timeRangeChanged, m_timeSignatureLane,
            &InfoLaneItem::setTimeRange);
    connect(m_canvas, &PianoRollCanvasItem::timeRangeChanged, m_timeLane,
            &InfoLaneItem::setTimeRange);
    connect(m_canvas, &PianoRollCanvasItem::keyRangeChanged, m_keyboardView,
            &PianoKeyboardItem::setKeyRange);
    connect(m_canvas, &PianoRollCanvasItem::keyHovered, m_keyboardView,
            &PianoKeyboardItem::setHoveredKeyIndex);
    connect(m_canvas, &PianoRollCanvasItem::keyHoverCleared, m_keyboardView,
            [this] { m_keyboardView->setHoveredKeyIndex(-1); });
    connect(m_canvas, &PianoRollCanvasItem::scaleChanged, this, &PianoRollView::scaleChanged);
    connect(m_canvas, &PianoRollCanvasItem::horizontalBarValueChanged, this,
            &PianoRollView::horizontalBarValueChanged);
    connect(m_canvas, &PianoRollCanvasItem::contextMenuRequested, this,
            [this](const PianoRollMenuContext &context) {
                m_contextMenuController->showMenu(context, m_clip, m_canvas, m_canvas, m_canvas);
            });
    connect(m_canvas, &PianoRollCanvasItem::autoPageTurnAvailabilityChanged, this,
            &PianoRollView::updateAutoPageTurnButtonView);
    connect(m_canvas, &PianoRollCanvasItem::timeRangeChanged, this,
            [this](double, double) { updatePianoRollVisibleRect(); });
    connect(m_canvas, &PianoRollCanvasItem::keyRangeChanged, this,
            [this](double, double) { updatePianoRollVisibleRect(); });
    m_canvas->setAutoPageTurn(appStatus->pianoRollAutoPageTurnEnabled);
}

void PianoRollView::setDataContext(SingingClip *clip) const {
    m_clip = clip;
    m_canvas->setDataContext(clip);
    m_phonemeView->setDataContext(clip);
    m_timelineView->setDataContext(clip);
    updatePresentationVisibility();
    updatePianoRollVisibleRect();
}

void PianoRollView::updatePresentationVisibility() const {
    const bool hasClip = m_clip != nullptr;
    m_timelineView->setVisible(hasClip);
    m_canvas->setVisible(hasClip);
    m_phonemeView->setVisible(hasClip);
    m_keyboardView->setVisible(hasClip);
    m_quick->hint->setVisible(!hasClip);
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
    m_trackColorIndex = index;
    m_keyboardView->setHighlightColor(AppColorPalette::instance()->keyHighlight(index));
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
    if (!m_clip || !m_canvas->window() || !m_canvas->isVisible())
        return false;
    m_canvas->forceActiveFocus(Qt::OtherFocusReason);
    return hasEditorFocus();
}

bool PianoRollView::hasEditorFocus() const {
    auto *window = m_canvas->window();
    auto *focus = window ? window->activeFocusItem() : nullptr;
    return focus && (focus == m_canvas || m_canvas->isAncestorOf(focus));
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
    if (!m_clip || appStatus->bottomPanelCollapsed || !m_canvas->window() ||
        !m_canvas->isVisible() || m_canvas->size().isEmpty()) {
        appStatus->pianoRollVisibleRect = QRectF();
        return;
    }
    const double start = startTick();
    const double end = endTick();
    const double top = topKeyIndex();
    const double bottom = bottomKeyIndex();
    // Use clip-local ticks so the arrangement overlay follows a moving clip.
    appStatus->pianoRollVisibleRect =
        QRectF(start - m_clip->start(), bottom, end - start, top - bottom);
}

void PianoRollView::updateAutoPageTurnButtonView(bool available) {
    appStatus->pianoRollAutoPageTurnAvailable = available;
}

void PianoRollView::updateInfoLanesVisibility() const {
    const auto *option = appOptions->appearance();
    const bool tempoVisible = m_clip && option->showTempoLane;
    const bool timeSignatureVisible = m_clip && option->showTimeSignatureLane;
    const bool timeVisible = m_clip && option->showTimeLane;
    m_tempoLane->setVisible(tempoVisible);
    m_timeSignatureLane->setVisible(timeSignatureVisible);
    m_timeLane->setVisible(timeVisible);
    m_tempoLaneHeader->setVisible(tempoVisible);
    m_timeSignatureLaneHeader->setVisible(timeSignatureVisible);
    m_timeLaneHeader->setVisible(timeVisible);
    m_quick->divider->setVisible(tempoVisible || timeSignatureVisible || timeVisible);
    layoutQuickPresentation();
}
