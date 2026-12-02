#ifndef EDITORTOUCHCONTROLLER_H
#define EDITORTOUCHCONTROLLER_H

#include "EditorTouchGesture.h"
#include "EditorTouchTarget.h"
#include "EditorInputSurface.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QStringList>

class QContextMenuEvent;
class QMouseEvent;
class QPointingDevice;
class QTimer;
class QTouchEvent;
class QWidget;

// Binds the headless gesture machine to a real widget.
//
// Single-finger gestures are translated into synthetic QMouseEvents that carry
// the originating touch device, so every existing mouse-driven interaction
// state machine keeps working untouched. Two-finger gestures never reach the
// interaction layer at all: they drive the viewport directly through
// EditorTouchTarget.
//
// Pen input is deliberately not handled here. A stylus is a mouse as far as
// this application is concerned, and letting the tablet events fall through
// makes Qt synthesize the mouse events for us (with the stylus device and
// Qt::MouseEventNotSynthesized, see QGuiApplicationPrivate::processTabletEvent).
//
// The long press context menu is ours. Windows had its own press and hold,
// which turned the same contact into a right click on release and drew a
// translucent square while the finger was down, and for a while that was left
// to run: matching its timing by hand is not worth it, and a menu opened
// mid-hold would be closed again by the right button Windows emitted on
// release. Now EditorSystemGestureSuppressor answers that gesture off for the
// windows this controller owns, so the machine decides on its own — 450 ms of
// stillness — and the menu is raised on release, which is the same timing the
// platform used and the only one that cannot feed the release to the menu.
//
// The controller also has to *swallow* foreign pointer events. Accepting a
// QTouchEvent stops Qt from synthesizing mouse events, but it does nothing
// about the ones the operating system generates on its own: Windows promotes
// the primary touch point to legacy mouse messages, which Qt forwards tagged
// Qt::MouseEventSynthesizedBySystem. Without swallowing them every finger drag
// runs twice, and even a two-finger gesture drags content because the promoted
// primary point keeps driving the interaction layer.
class EditorTouchController final : public QObject {
    Q_OBJECT

public:
    EditorTouchController(EditorTouchTarget *target, QWidget *widget,
                          QWidget *eventTarget = nullptr, QObject *parent = nullptr);
    EditorTouchController(EditorTouchTarget *target, QQuickItem *item);
    ~EditorTouchController() override;

    // Call from the widget's event()/viewportEvent() override. Returns true
    // when the event was consumed and must not reach the base class.
    bool handleEvent(QEvent *event);

    // Drop everything in flight (hide/deactivate/edit mode change).
    void cancel();

    [[nodiscard]] bool isGestureActive() const;

    // The touch event probe (Developer options). Every line it writes carries
    // the EditorTouchController tag, which is what the log window filters by.
    [[nodiscard]] static bool isProbeEnabled();

private:
    EditorTouchController(EditorTouchTarget *target, EditorInputSurface surface,
                          EditorInputSurface eventTarget, QObject *parent);
    bool handleTouchEvent(QTouchEvent *event);
    // True when the event was produced from touch by someone other than this
    // controller and must not reach the interaction layer. Judged by the
    // device the event carries, never by QEvent::source(): that value is
    // sticky on Windows, so a touch contact that follows a mouse or touchpad
    // WM_POINTER arrives promoted as MouseEventNotSynthesized and would run a
    // ghost drag through the interaction layer mid-gesture. Touchscreen
    // devices are the duplicates and get swallowed; mouse, touchpad and pen
    // devices belong to their own paths and pass.
    bool swallowForeignMouseEvent(QMouseEvent *event);
    // Decides whether a context menu may reach the widget. Only a long press
    // that we resolved into a menu is allowed through while touch owns the
    // interaction.
    bool filterContextMenuEvent(QContextMenuEvent *event);
    // Is a context menu arriving right now attributable to a touch gesture of
    // ours? True during a gesture and for a short grace period after it. With
    // the system's press and hold answered off this should never match a
    // platform menu any more, so it is a safety net.
    [[nodiscard]] bool touchOwnsContextMenu() const;
    // Raise, on release, the menu a long press asked for. Queued rather than
    // sent: a context menu runs a nested event loop through exec(), and doing
    // that from inside touch delivery wedges the gesture stream.
    void raiseContextMenu(const QPointF &position);
    // Forget a menu that was owed but will never be raised (a new gesture, a
    // widget-driven cancel).
    void dropPendingContextMenu();
    void dispatch(const EditorTouchGesture::Events &events);
    void onSingleBegin(const EditorTouchGesture::Event &event);
    void onSingleMove(const EditorTouchGesture::Event &event);
    void onSingleEnd(const EditorTouchGesture::Event &event);
    void onSingleCancel();
    void onLongPress(const EditorTouchGesture::Event &event);
    void finishStream();

    void sendSyntheticMouse(QEvent::Type type, const QPointF &position, Qt::MouseButton button,
                            Qt::MouseButtons buttons);
    void postContextMenu(const QPointF &position);

    void armLongPressTimer();
    void disarmLongPressTimer();

    void startInertia(const QPointF &velocity);
    void stopInertia();
    void onInertiaFrame();

    [[nodiscard]] qint64 now() const;

    EditorTouchTarget *m_target;
    EditorInputSurface m_surface;
    EditorInputSurface m_eventTarget;
    const QPointingDevice *m_device = nullptr;

    EditorTouchGesture m_gesture;
    QElapsedTimer m_clock;
    QTimer *m_longPressTimer;
    QTimer *m_inertiaTimer;

    // Single-finger stream state.
    bool m_syntheticStreamActive = false;
    // True while a synthetic mouse event constructed by sendSyntheticMouse is
    // being delivered synchronously. Those events carry the touch device (that
    // is how EditorPointer recognizes a finger-driven stream), so the swallow
    // check must let them through rather than eat our own presses and moves.
    bool m_sendingSyntheticMouse = false;
    // A held press over blank canvas becomes a rubber band, but only once the
    // finger actually travels. Until then the synthetic press is held back, so
    // that a press and hold which never moves stays a context menu instead of
    // silently clearing the selection with a zero-sized rubber band.
    bool m_pressDeferred = false;
    QPointF m_deferredPressPosition;
    bool m_panStreamActive = false;
    QPointF m_lastStreamPosition;
    QPointF m_panVelocity;
    qint64 m_panTimestamp = 0;

    // A touch stream an active inline text editor took over: every event of
    // the point is forwarded to the editor and the gesture machine never sees
    // it, because only the canvas delivery reaches every event of a stream
    // reliably.
    bool m_textRelayActive = false;
    int m_textRelayPointId = -1;

    QPointF m_inertiaVelocity;
    qint64 m_inertiaTimestamp = 0;
    // A long press resolved into "open a menu here", so the menu is owed: it is
    // raised when the last finger leaves the glass, which is the timing Windows
    // itself used and the only one that cannot hand the release to the menu.
    bool m_menuPending = false;
    // Where that long press happened.
    QPointF m_pendingContextMenuPosition;
    // The menu we owe has been posted, so the next context menu event is ours
    // and must be let through. Cleared when it arrives.
    bool m_contextMenuExpected = false;
    // When the last touch event arrived, so that a context menu can be traced
    // back to a finger even after the gesture has ended.
    qint64 m_lastTouchActivityMs = -1;

    // Probe scratch state, only touched while the developer option is on.
    bool m_probeActive = false;
    QStringList m_probeEmitted;
};

#endif // EDITORTOUCHCONTROLLER_H
