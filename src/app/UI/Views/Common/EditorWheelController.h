#ifndef EDITORWHEELCONTROLLER_H
#define EDITORWHEELCONTROLLER_H

#include "EditorTouchGesture.h"

#include <QElapsedTimer>
#include <QPointF>
#include <QPointer>
#include <QTimer>

#include <lite/GUI/Controls/WheelInputController.h>

class EditorTouchTarget;
class EditorViewportController;
class QEvent;
class QNativeGestureEvent;
class QPointingDevice;
class QQuickItem;
class QWheelEvent;

// Wheel and precision-touchpad input for the editor views.
//
// Discrete mouse wheels go through WheelInputController: stepping, remainder
// accumulation and (when the appearance animation switch is on) animated
// jumps. A precision touchpad is handled on top of that: its pixelDelta wheel
// events pan the viewport instantly, the pinch arrives as native gesture
// events, and a flick that ends with ScrollEnd glides on with the same decay
// the two-finger touch pan uses. When the system itself keeps scrolling
// (ScrollMomentum) only its increments are applied, so the two inertias never
// stack.
//
// The pan and pinch strokes are applied through the view's EditorTouchTarget,
// which is the same surface the two-finger touch gestures drive; both paths
// therefore share the axis-lock policy and zoom anchors.
class EditorWheelController final {
public:
    // Bind wheel input to the viewport and route touchpad gestures to touchTarget.
    EditorWheelController(EditorViewportController *viewport, EditorTouchTarget *touchTarget,
                          QQuickItem *surface);
    // For editors that own their wheel targets, coordinate the existing wheel
    // routing with precision-touchpad gestures on the same input surface.
    EditorWheelController(EditorTouchTarget *touchTarget, WheelInputController &viewInput,
                          QQuickItem *surface);

    bool handleWheel(QWheelEvent *event);
    bool handleNativeGesture(QNativeGestureEvent *event);
    bool handleTouchpadEvent(QEvent *event);
    bool horizontalScale(QWheelEvent *event);
    bool verticalScale(QWheelEvent *event);
    bool horizontalScroll(QWheelEvent *event);
    bool verticalScroll(QWheelEvent *event);
    void stop();
    void cancelGesture();
    // True while an active wheel gesture, animation, glide, or pinch still
    // changes horizontal scale or offset. Vertical-only navigation is excluded.
    [[nodiscard]] bool isHorizontalNavigationActive() const;

private:
    void initializeGlide();
    void beginNativeZoom(const QPointingDevice *device);
    void applyPendingZoom();
    void zoomBy(double factor);
    // Touchpad bookkeeping shared by every wheel entry point. Input other than
    // the current stroke cancels a glide. ScrollUpdate keeps that stroke's
    // velocity so ScrollEnd can glide with it. `resolvedAction` limits the pan
    // velocity and the glide to scroll strokes: a zoom stream (Ctrl/Alt on the
    // touchpad) must not leave a pan behind when the flick ends.
    void noteWheelInput(const QWheelEvent *event, WheelInputController::Action resolvedAction);
    void trackPanVelocity(const QWheelEvent *event);
    void startPanGlide();
    // `forgetVelocity` drops the speed estimate. A ScrollUpdate of the stroke
    // that is still being measured passes false, so ScrollEnd can glide with
    // the speed those updates accumulated.
    void stopPanGlide(bool forgetVelocity = true);
    void onGlideFrame();
    [[nodiscard]] qint64 now() const;

    EditorViewportController *m_viewport;
    EditorTouchTarget *m_touchTarget;
    QPointer<QQuickItem> m_surface;
    WheelInputController m_ownedInput;
    WheelInputController *m_input = nullptr;

    QElapsedTimer m_clock;
    QTimer m_glideTimer;
    bool m_panGliding = false;
    bool m_horizontalGestureActive = false;
    QPointF m_panVelocity; // px/s, in panTouchViewportBy direction
    qint64 m_glideLastMs = 0;
    // The system is gliding on its own (ScrollMomentum); its increments are
    // applied but no glide of our own may be started on top of them.
    bool m_systemMomentum = false;
    QPointF m_zoomAnchor;
    EditorTouchGesture m_touchpadGesture;
    const QPointingDevice *m_touchpadDevice = nullptr;
    const QPointingDevice *m_zoomDevice = nullptr;
    Qt::Orientations m_zoomAxes;
    bool m_nativeZoomActive = false;
    bool m_zoomUsesContacts = false;
    // The pinch came from EditorTouchpadPointerSource, which publishes the axis.
    bool m_zoomUsesPad = false;
    double m_pendingZoomFactor = 1.0;
};

#endif // EDITORWHEELCONTROLLER_H
