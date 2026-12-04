#include "ParamEditorGraphicsView.h"
#include "SpeakerMixEditorView.h"

#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorTouchController.h"

#include <lite/Support/ObjectContext.h>
#include <QNativeGestureEvent>
#include <QQuickWindow>
#include <QWheelEvent>
#include <cmath>
#include <utility>

ParamEditorGraphicsView::ParamEditorGraphicsView(const ParamProperties &foreground,
                                                 const ParamProperties &background,
                                                 QQuickItem *parent)
    : ParamEditorItem(foreground, background, parent), m_wheel(this, m_wheelInput, this) {
    m_touch = new EditorTouchController(this, this);
    m_pen = new EditorPenController(this, this);
    setAcceptTouchEvents(true);
    speakerMixView()->setAcceptHoverEvents(true);
    connect(this, &QQuickItem::windowChanged, this, &ParamEditorGraphicsView::bindNativeWindow);
    connect(this, &QQuickItem::visibleChanged, this, [this] {
        if (!isVisible())
            cancelInput();
    });
    bindNativeWindow();
}

ParamEditorGraphicsView::~ParamEditorGraphicsView() {
    // The Quick base emits scene notifications while detaching from its window.
    disconnect(this, nullptr, this, nullptr);
    disconnect(m_nativeActivation);
    if (m_nativeWindow)
        m_nativeWindow->removeEventFilter(this);
    cancelInput();
    delete std::exchange(m_touch, nullptr);
    delete std::exchange(m_pen, nullptr);
}

void ParamEditorGraphicsView::bindNativeWindow() {
    if (m_nativeWindow) {
        m_nativeWindow->removeEventFilter(this);
        cancelInput();
    }
    disconnect(m_nativeActivation);
    m_nativeWindow = window();
    if (m_nativeWindow) {
        m_nativeWindow->installEventFilter(this);
        if (auto *display = EditorInputSurface(this).renderWindow()) {
            m_nativeActivation = connect(display, &QWindow::activeChanged, this, [this, display] {
                if (!display->isActive())
                    cancelInput();
            });
        }
    }
}

void ParamEditorGraphicsView::cancelInput() {
    m_touch->cancel();
    m_pen->interrupt();
    m_wheel.cancelGesture();
    interruptPointer();
}

bool ParamEditorGraphicsView::event(QEvent *event) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (m_touch && m_pen && !m_editorInputBlocked) {
        if (m_pen->handleEvent(event) || m_touch->handleEvent(event) ||
            m_wheel.handleTouchpadEvent(event))
            return true;
        if (event->type() == QEvent::NativeGesture &&
            m_wheel.handleNativeGesture(static_cast<QNativeGestureEvent *>(event)))
            return true;
    }
    return ParamEditorItem::event(event);
}

bool ParamEditorGraphicsView::eventFilter(QObject *watched, QEvent *event) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (watched == m_nativeWindow && event->type() == QEvent::WindowDeactivate)
        cancelInput();
    if (!m_editorInputBlocked && watched == m_nativeWindow) {
        if (event->type() == QEvent::Wheel && isVisible()) {
            // Preserve modifier changes across continuous updates before Quick takes the grab.
            auto *wheel = static_cast<QWheelEvent *>(event);
            const auto position = mapFromScene(wheel->position());
            if (contains(position)) {
                QWheelEvent local(position, wheel->globalPosition(), wheel->pixelDelta(),
                                  wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
                                  wheel->phase(), wheel->inverted(), wheel->source(),
                                  wheel->pointingDevice());
                local.setTimestamp(wheel->timestamp());
                routeWheel(&local);
                if (local.isAccepted()) {
                    event->accept();
                    return true;
                }
            }
        }
        if (m_pen->handleWindowTablet(*this, event))
            return true;
    }
    return ParamEditorItem::eventFilter(watched, event);
}

void ParamEditorGraphicsView::setEditorInputBlocked(bool blocked) {
    if (m_editorInputBlocked == blocked)
        return;
    m_editorInputBlocked = blocked;
    if (blocked) {
        cancelInput();
        m_wheel.stop();
        leaveCanvas();
        speakerMixView()->clearHover();
    }
}

EditorTouchTarget::BlankDragAction ParamEditorGraphicsView::touchBlankDragAction() const {
    return touchFingerEdits() ? BlankDragAction::SyntheticMouse : BlankDragAction::Pan;
}

bool ParamEditorGraphicsView::touchFingerEdits() const {
    return fingerEditingEnabled();
}

void ParamEditorGraphicsView::abortPenEraseStroke() {
    discardAction();
    endPenEraserStroke();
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
