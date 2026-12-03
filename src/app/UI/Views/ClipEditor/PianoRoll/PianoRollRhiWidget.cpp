#include "PianoRollRhiWidget.h"

#include "UI/Utils/QuickWidgetOrigin.h"
#include <QCoreApplication>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QQuickWindow>

using namespace ClipEditorGlobal;

PianoRollRhiWidget::PianoRollRhiWidget(QWidget *parent)
    : EditorRhiWidget(
          QStringLiteral("PianoRollRhi"),
          new PianoRollCanvasItem(nullptr, PianoRollCanvasItem::ThemeSource::HostProperties),
          parent),
      m_canvas(static_cast<PianoRollCanvasItem *>(canvasItem())) {
    setObjectName(QStringLiteral("PianoRollRhiWidget"));
    setMouseTracking(true);
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_TouchPadAcceptSingleTouchEvents);
    m_canvas->setFocus(true);
    m_canvas->setCanvasFont(font());
    m_canvas->setPresentationEnabled(isVisible());
    observeQuickWidgetOrigin(*this, *m_canvas,
                             [this](QPointF origin) { m_canvas->setRasterOrigin(origin); });
    connect(m_canvas, &PianoRollCanvasItem::timeRangeChanged, this,
            &PianoRollRhiWidget::timeRangeChanged);
    connect(m_canvas, &PianoRollCanvasItem::keyRangeChanged, this,
            &PianoRollRhiWidget::keyRangeChanged);
    connect(m_canvas, &PianoRollCanvasItem::scaleChanged, this, &PianoRollRhiWidget::scaleChanged);
    connect(m_canvas, &PianoRollCanvasItem::horizontalBarValueChanged, this,
            &PianoRollRhiWidget::horizontalBarValueChanged);
    connect(m_canvas, &PianoRollCanvasItem::keyHovered, this, &PianoRollRhiWidget::keyHovered);
    connect(m_canvas, &PianoRollCanvasItem::keyHoverCleared, this,
            &PianoRollRhiWidget::keyHoverCleared);
    connect(m_canvas, &PianoRollCanvasItem::contextMenuRequested, this,
            &PianoRollRhiWidget::contextMenuRequested);
    connect(m_canvas, &PianoRollCanvasItem::autoPageTurnAvailabilityChanged, this,
            &PianoRollRhiWidget::autoPageTurnAvailabilityChanged);
}

bool PianoRollRhiWidget::event(QEvent *event) {
    switch (event->type()) {
        case QEvent::Enter: {
            // A child widget's window position includes its parent layout. This Quick scene
            // starts at the widget's own top-left.
            const auto *enter = static_cast<QEnterEvent *>(event);
            QEnterEvent local(enter->position(), enter->position(), enter->globalPosition(),
                              enter->pointingDevice());
            local.setTimestamp(enter->timestamp());
            const bool handled = QCoreApplication::sendEvent(quickWindow(), &local);
            event->setAccepted(local.isAccepted());
            return handled;
        }
        case QEvent::ShortcutOverride:
        case QEvent::KeyPress: {
            const auto *focus = quickWindow()->activeFocusItem();
            // Closing a native menu can restore widget focus before the Quick focus item.
            if (!focus || focus == quickWindow()->contentItem()) {
                event->setAccepted(event->type() == QEvent::KeyPress);
                QCoreApplication::sendEvent(m_canvas, event);
                if (event->isAccepted())
                    return true;
            }
            break;
        }
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            // The scene graph replays its last hover when items move under a stationary pointer.
            if (event->type() == QEvent::MouseMove && !mouse->buttons()) {
                QMouseEvent local(mouse->type(), mouse->position(), mouse->position(),
                                  mouse->globalPosition(), mouse->button(), mouse->buttons(),
                                  mouse->modifiers(), mouse->source(), mouse->pointingDevice());
                local.setTimestamp(mouse->timestamp());
                const bool handled = QCoreApplication::sendEvent(quickWindow(), &local);
                event->setAccepted(local.isAccepted());
                // Quick applies the hovered item's cursor to the native render window.
                if (const auto *host = window()->windowHandle(); host && cursor() != host->cursor())
                    setCursor(host->cursor());
                return handled;
            }
            const auto *grabber = quickWindow()->mouseGrabberItem();
            if ((!grabber || grabber == m_canvas) &&
                !m_canvas->inlineEditorContains(mouse->position())) {
                // The widget owns the desktop mouse sequence, including a drag beginning on a
                // double click.
                QCoreApplication::sendEvent(m_canvas, event);
                if (event->type() == QEvent::MouseButtonRelease && !mouse->buttons()) {
                    QHoverEvent hover(QEvent::HoverMove, mouse->position(),
                                      mouse->globalPosition(), mouse->position(),
                                      mouse->modifiers(), mouse->pointingDevice());
                    hover.setTimestamp(mouse->timestamp());
                    QCoreApplication::sendEvent(quickWindow(), &hover);
                }
                if (cursor() != m_canvas->cursor())
                    setCursor(m_canvas->cursor());
                return true;
            }
            break;
        }
        case QEvent::Leave:
            m_canvas->clearPointerHover();
            unsetCursor();
            break;
        case QEvent::NativeGesture:
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd:
        case QEvent::TouchCancel:
        case QEvent::TabletPress:
        case QEvent::TabletMove:
        case QEvent::TabletRelease:
            if (m_canvas->routePointerInput(event))
                return true;
            break;
        case QEvent::ContextMenu:
            event->ignore();
            QCoreApplication::sendEvent(quickWindow(), event);
            if (event->isAccepted())
                return true;
            break;
        case QEvent::Show:
        case QEvent::Hide:
            m_canvas->setPresentationEnabled(event->type() == QEvent::Show);
            break;
        case QEvent::WindowDeactivate:
            m_canvas->interruptNavigation();
            break;
        case QEvent::FontChange:
            m_canvas->setCanvasFont(font());
            break;
        case QEvent::LanguageChange:
            m_canvas->requestSnapshot();
            break;
        default:
            break;
    }
    return EditorRhiWidget::event(event);
}

void PianoRollRhiWidget::setDataContext(SingingClip *clip) {
    m_canvas->setDataContext(clip);
}

void PianoRollRhiWidget::setTrackColorIndex(int index) {
    m_canvas->setTrackColorIndex(index);
}

double PianoRollRhiWidget::startTick() const {
    return m_canvas->startTick();
}

double PianoRollRhiWidget::endTick() const {
    return m_canvas->endTick();
}

double PianoRollRhiWidget::topKeyIndex() const {
    return m_canvas->topKeyIndex();
}

double PianoRollRhiWidget::bottomKeyIndex() const {
    return m_canvas->bottomKeyIndex();
}

double PianoRollRhiWidget::centerKeyIndex() const {
    return m_canvas->centerKeyIndex();
}

double PianoRollRhiWidget::scaleX() const {
    return m_canvas->scaleX();
}

double PianoRollRhiWidget::scaleY() const {
    return m_canvas->scaleY();
}

int PianoRollRhiWidget::horizontalBarValue() const {
    return m_canvas->horizontalBarValue();
}

PianoRollViewState PianoRollRhiWidget::viewState() const {
    return m_canvas->viewState();
}

bool PianoRollRhiWidget::centerAt(double tick, double keyIndex) {
    return m_canvas->centerAt(tick, keyIndex);
}

bool PianoRollRhiWidget::setViewScale(double horizontalScale, double verticalScale) {
    return m_canvas->setViewScale(horizontalScale, verticalScale);
}

void PianoRollRhiWidget::setAutoPageTurn(bool enabled) {
    m_canvas->setAutoPageTurn(enabled);
}

HistoryFocusVisibility PianoRollRhiWidget::focusVisibility(const HistoryFocus &focus) const {
    return m_canvas->focusVisibility(focus);
}

bool PianoRollRhiWidget::revealFocus(const HistoryFocus &focus, bool animated) {
    return m_canvas->revealFocus(focus, animated);
}

void PianoRollRhiWidget::setEditMode(ClipEditorGlobal::PianoRollEditMode mode) {
    m_canvas->setEditMode(mode);
}

void PianoRollRhiWidget::showPianoRollPastePreview(const PianoRollPastePreviewData &data,
                                                   int globalTick) {
    m_canvas->showPianoRollPastePreview(data, globalTick);
}

void PianoRollRhiWidget::clearPianoRollPastePreview() {
    m_canvas->clearPianoRollPastePreview();
}

void PianoRollRhiWidget::showPianoRollSplitPreview(int noteId, int globalTick) {
    m_canvas->showPianoRollSplitPreview(noteId, globalTick);
}

void PianoRollRhiWidget::clearPianoRollSplitPreview() {
    m_canvas->clearPianoRollSplitPreview();
}

void PianoRollRhiWidget::setSelectedAnchorInterpolation(PianoRollAnchorMode mode) {
    m_canvas->setSelectedAnchorInterpolation(mode);
}

void PianoRollRhiWidget::deleteSelectedAnchors() {
    m_canvas->deleteSelectedAnchors();
}

void PianoRollRhiWidget::onWheelHorScale(QWheelEvent *event) {
    m_canvas->onWheelHorScale(event);
}

void PianoRollRhiWidget::onWheelVerScale(QWheelEvent *event) {
    m_canvas->onWheelVerScale(event);
}

void PianoRollRhiWidget::onWheelHorScroll(QWheelEvent *event) {
    m_canvas->onWheelHorScroll(event);
}

void PianoRollRhiWidget::onWheelVerScroll(QWheelEvent *event) {
    m_canvas->onWheelVerScroll(event);
}

void PianoRollRhiWidget::setHorizontalBarValue(int value) {
    m_canvas->setHorizontalBarValue(value);
}

void PianoRollRhiWidget::setPlaybackPosition(double tick) {
    m_canvas->setPlaybackPosition(tick);
}

void PianoRollRhiWidget::setLastPlaybackPosition(double tick) {
    m_canvas->setLastPlaybackPosition(tick);
}
