#include "ParamEditorGraphicsView.h"
#include "SpeakerMixEditorView.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"

#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QQuickWindow>
#include <QResizeEvent>
#include <QWheelEvent>
#include <cmath>

ParamEditorGraphicsView::ParamEditorGraphicsView(const ParamProperties &foreground,
                                                 const ParamProperties &background, QWidget *parent)
    : QQuickWidget(parent), m_wheel(this, m_wheelInput, this) {
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_TouchPadAcceptSingleTouchEvents);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setClearColor(Qt::transparent);
    m_item = new ParamEditorItem(foreground, background);
    m_item->speakerMixView()->setAcceptHoverEvents(false);
    m_item->setPopupParent(this);
    m_item->setCanvasFont(font());
    m_presentation = new QuickWidgetPresentation(*this, *m_item);
    m_item->setHostBackground(observeEmbeddedQuickWidgetBackground(
        *this, *m_item, [item = m_item](QPointF origin) { item->setWindowOrigin(origin); }));
    m_item->installEventFilter(this);
    connect(m_item, &QQuickItem::windowChanged, this, &ParamEditorGraphicsView::bindNativeWindow);
    connect(m_item, &QQuickItem::visibleChanged, this, [this] {
        if (m_presentation->isExternal() && !m_item->isVisible())
            interruptPointer();
    });
    connect(m_item, &ParamEditorItem::wheelHorScale, this, &ParamEditorGraphicsView::wheelHorScale);
    connect(m_item, &ParamEditorItem::wheelHorScroll, this,
            &ParamEditorGraphicsView::wheelHorScroll);
    connect(m_item, &ParamEditorItem::horizontalPanRequested, this,
            &ParamEditorGraphicsView::horizontalPanRequested);
    m_touch = new EditorTouchController(this, this);
    m_pen = new EditorPenController(this, this);
}

ParamEditorGraphicsView::~ParamEditorGraphicsView() {
    m_item->removeEventFilter(this);
    disconnect(m_item, &QQuickItem::windowChanged, this, &ParamEditorGraphicsView::bindNativeWindow);
    if (m_nativeWindow)
        m_nativeWindow->removeEventFilter(this);
    interruptPointer();
    delete std::exchange(m_touch, nullptr);
    delete std::exchange(m_pen, nullptr);
}

void ParamEditorGraphicsView::attachQuickPresentation(QQuickItem *slot) {
    const bool changedMode = m_presentation->isExternal() != bool(slot);
    if (changedMode)
        interruptPointer();
    m_presentation->attach(slot);
    if (!changedMode)
        return;
    delete m_touch;
    delete m_pen;
    m_touch = slot ? new EditorTouchController(this, m_item) : new EditorTouchController(this, this);
    m_pen = slot ? new EditorPenController(this, m_item) : new EditorPenController(this, this);
    m_wheel.setInputSurface(slot ? EditorInputSurface(m_item) : EditorInputSurface(this));
    m_item->setAcceptTouchEvents(slot != nullptr);
    m_item->speakerMixView()->clearHover();
    m_item->speakerMixView()->setAcceptHoverEvents(slot != nullptr);
    bindNativeWindow();
}

void ParamEditorGraphicsView::bindNativeWindow() {
    disconnect(m_nativeActivation);
    if (m_nativeWindow)
        m_nativeWindow->removeEventFilter(this);
    m_nativeWindow = m_presentation->isExternal() ? m_item->window() : nullptr;
    if (m_nativeWindow) {
        m_nativeWindow->installEventFilter(this);
        auto *display = EditorInputSurface(m_item).renderWindow();
        m_item->setPopupParent(display && display->handle() ? QWidget::find(display->winId())
                                                           : nullptr);
        if (display) {
            m_nativeActivation = connect(display, &QWindow::activeChanged, this, [this, display] {
                if (!display->isActive())
                    interruptPointer();
            });
        }
    } else {
        m_item->setPopupParent(this);
    }
}

void ParamEditorGraphicsView::interruptPointer() {
    if (m_touch)
        m_touch->cancel();
    if (m_pen)
        m_pen->interrupt();
    m_wheel.cancelGesture();
    m_item->interruptPointer();
}

bool ParamEditorGraphicsView::eventFilter(QObject *watched, QEvent *event) {
    if (!m_editorInputBlocked && m_presentation && m_presentation->isExternal()) {
        if (watched == m_item) {
            if (m_pen->handleEvent(event) || m_touch->handleEvent(event) ||
                m_wheel.handleTouchpadEvent(event))
                return true;
            if (event->type() == QEvent::NativeGesture &&
                m_wheel.handleNativeGesture(static_cast<QNativeGestureEvent *>(event)))
                return true;
        } else if (watched == m_nativeWindow) {
            if (event->type() == QEvent::Wheel && m_item->isVisible()) {
                // Preserve modifier changes across continuous updates before Quick takes the grab.
                auto *wheel = static_cast<QWheelEvent *>(event);
                const auto position = m_item->mapFromScene(wheel->position());
                if (m_item->contains(position)) {
                    QWheelEvent local(position, wheel->globalPosition(), wheel->pixelDelta(),
                                      wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
                                      wheel->phase(), wheel->inverted(), wheel->source(),
                                      wheel->pointingDevice());
                    local.setTimestamp(wheel->timestamp());
                    m_item->routeWheel(&local);
                    if (local.isAccepted()) {
                        event->accept();
                        return true;
                    }
                }
            }
            if (m_pen->handleWindowTablet(*m_item, event))
                return true;
        }
    }
    return QQuickWidget::eventFilter(watched, event);
}

bool ParamEditorGraphicsView::event(QEvent *event) {
    if (event->type() == QEvent::FontChange && m_item)
        m_item->setCanvasFont(font());
    if (!m_pen || !m_touch || m_editorInputBlocked || m_presentation->isExternal())
        return QQuickWidget::event(event);
    if (m_pen->handleEvent(event) || m_touch->handleEvent(event) ||
        m_wheel.handleTouchpadEvent(event))
        return true;
    switch (event->type()) {
        case QEvent::Wheel: {
            // The panel shares the piano roll's scroll stream, including consecutive
            // precision-wheel updates whose keyboard modifiers can change mid-gesture.
            m_item->routeWheel(static_cast<QWheelEvent *>(event));
            return event->isAccepted();
        }
        case QEvent::WindowDeactivate:
        case QEvent::Hide:
            m_touch->cancel();
            m_pen->interrupt();
            m_item->interruptPointer();
            break;
        case QEvent::Enter:
            updateWidgetHover(static_cast<QEnterEvent *>(event)->position());
            break;
        case QEvent::MouseMove: {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            if (!mouse->buttons())
                updateWidgetHover(mouse->position());
            break;
        }
        case QEvent::Leave:
            m_item->leaveCanvas();
            m_item->speakerMixView()->clearHover();
            unsetCursor();
            break;
        case QEvent::ContextMenu: {
            auto *menu = static_cast<QContextMenuEvent *>(event);
            m_item->contextMenuAt(menu->pos(), menu->globalPos());
            event->accept();
            return true;
        }
        case QEvent::KeyPress:
        case QEvent::ShortcutOverride:
            if (m_item->handleEditorKey(static_cast<QKeyEvent *>(event)->key(),
                                        event->type() == QEvent::KeyPress)) {
                event->accept();
                return true;
            }
            break;
        case QEvent::NativeGesture:
            if (m_wheel.handleNativeGesture(static_cast<QNativeGestureEvent *>(event)))
                return true;
            break;
        default:
            break;
    }
    return QQuickWidget::event(event);
}

void ParamEditorGraphicsView::updateWidgetHover(const QPointF &position) {
    auto *mix = m_item->speakerMixView();
    if (!mix->isVisible()) {
        m_item->hoverAt(position);
        return;
    }
    mix->hoverAt(mix->mapFromItem(m_item, position), mapToGlobal(position));
    if (cursor() != mix->cursor())
        setCursor(mix->cursor());
}

void ParamEditorGraphicsView::setEditorInputBlocked(bool blocked) {
    if (m_editorInputBlocked == blocked)
        return;
    m_editorInputBlocked = blocked;
    if (blocked) {
        m_touch->cancel();
        m_pen->interrupt();
        m_wheel.stop();
        m_item->interruptPointer();
        m_item->leaveCanvas();
        m_item->speakerMixView()->clearHover();
    }
}

void ParamEditorGraphicsView::resizeEvent(QResizeEvent *event) {
    QQuickWidget::resizeEvent(event);
    emit sizeChanged(event->size());
}

void ParamEditorGraphicsView::stopTouchViewportAnimation() {
    m_wheel.stop();
}

void ParamEditorGraphicsView::panTouchViewportBy(const QPointF &deltaPixels) {
    if (deltaPixels.x())
        emit horizontalPanRequested(deltaPixels.x());
}

void ParamEditorGraphicsView::zoomTouchViewportBy(double horizontalFactor, double verticalFactor,
                                                  const QPointF &anchor) {
    const auto width = m_item->width();
    const auto height = m_item->height();
    if (width > 0 && std::isfinite(horizontalFactor) && horizontalFactor > 0 &&
        horizontalFactor != 1) {
        const double pivot = startTick() + (endTick() - startTick()) * anchor.x() / width;
        const double center =
            pivot + (0.5 - anchor.x() / width) * (endTick() - startTick()) / horizontalFactor;
        emit horizontalZoomRequested(center, scaleX() * horizontalFactor);
    }
    if (height > 0 && std::isfinite(verticalFactor) && verticalFactor > 0 &&
        verticalFactor != 1) {
        const auto [lo, hi] = normalizedValueViewport();
        const double position = std::clamp(1.0 - anchor.y() / height, 0.0, 1.0);
        const double span = std::min(1.0, (hi - lo) / verticalFactor);
        const double center = std::clamp(lo + position * (hi - lo) + (0.5 - position) * span,
                                         span * 0.5, 1.0 - span * 0.5);
        setValueViewport(center, 1.0 / span);
    }
}
