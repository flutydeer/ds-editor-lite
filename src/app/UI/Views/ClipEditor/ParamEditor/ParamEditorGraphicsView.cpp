#include "ParamEditorGraphicsView.h"
#include "UI/Utils/QuickWidgetOrigin.h"

#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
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
    m_item->setPopupParent(this);
    m_item->setCanvasFont(font());
    setContent({}, nullptr, m_item);
    m_item->setHostBackground(observeQuickWidgetBackground(
        *this, *m_item, [item = m_item](QPointF origin) { item->setWindowOrigin(origin); }));
    connect(m_item, &ParamEditorItem::wheelHorScale, this, &ParamEditorGraphicsView::wheelHorScale);
    connect(m_item, &ParamEditorItem::wheelHorScroll, this,
            &ParamEditorGraphicsView::wheelHorScroll);
    connect(m_item, &ParamEditorItem::horizontalPanRequested, this,
            &ParamEditorGraphicsView::horizontalPanRequested);
    m_touch = new EditorTouchController(this, this);
    m_pen = new EditorPenController(this, this);
}

ParamEditorGraphicsView::~ParamEditorGraphicsView() {
    m_touch->cancel();
    m_pen->interrupt();
    delete std::exchange(m_touch, nullptr);
    delete std::exchange(m_pen, nullptr);
}

bool ParamEditorGraphicsView::event(QEvent *event) {
    if (!m_pen || !m_touch || m_editorInputBlocked)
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
            m_item->hoverAt(static_cast<QEnterEvent *>(event)->position());
            break;
        case QEvent::MouseMove: {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            if (!mouse->buttons())
                m_item->hoverAt(mouse->position());
            break;
        }
        case QEvent::Leave:
            m_item->leaveCanvas();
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
        case QEvent::FontChange:
            m_item->setCanvasFont(font());
            break;
        default:
            break;
    }
    return QQuickWidget::event(event);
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
    if (width() > 0 && std::isfinite(horizontalFactor) && horizontalFactor > 0 &&
        horizontalFactor != 1) {
        const double pivot = startTick() + (endTick() - startTick()) * anchor.x() / width();
        const double center =
            pivot + (0.5 - anchor.x() / width()) * (endTick() - startTick()) / horizontalFactor;
        emit horizontalZoomRequested(center, scaleX() * horizontalFactor);
    }
    if (height() > 0 && std::isfinite(verticalFactor) && verticalFactor > 0 &&
        verticalFactor != 1) {
        const auto [lo, hi] = normalizedValueViewport();
        const double position = std::clamp(1.0 - anchor.y() / height(), 0.0, 1.0);
        const double span = std::min(1.0, (hi - lo) / verticalFactor);
        const double center = std::clamp(lo + position * (hi - lo) + (0.5 - position) * span,
                                         span * 0.5, 1.0 - span * 0.5);
        setValueViewport(center, 1.0 / span);
    }
}
