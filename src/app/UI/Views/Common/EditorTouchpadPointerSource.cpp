#include "EditorTouchpadPointerSource.h"

#include "EditorTouchpadMotion.h"

#include <QList>
#include <QPointer>
#include <QWidget>

#ifdef Q_OS_WIN
#  include <QAbstractNativeEventFilter>
#  include <QAbstractScrollArea>
#  include <QApplication>
#  include <QCursor>
#  include <QElapsedTimer>
#  include <QNativeGestureEvent>
#  include <QPointingDevice>
#  include <QWheelEvent>
#  include <QWindow>

#  include <windows.h>

#  include <cmath>

namespace {
    // Both entry points are documented for Windows 11 and absent from older SDK
    // headers, so they are resolved at runtime. A system without them keeps the
    // platform's own wheel conversion, which is what this source replaces.
    using RegisterTouchpadCapableWindowFn = BOOL(WINAPI *)(HWND, BOOL);
    using GetPointerFrameTouchpadInfoFn = BOOL(WINAPI *)(UINT32, UINT32 *, POINTER_TOUCH_INFO *);

    RegisterTouchpadCapableWindowFn registerTouchpadCapableWindowFn() {
        static const auto function = [] {
            const HMODULE user32 = GetModuleHandleW(L"user32.dll");
            if (!user32)
                return static_cast<RegisterTouchpadCapableWindowFn>(nullptr);
            return reinterpret_cast<RegisterTouchpadCapableWindowFn>(
                GetProcAddress(user32, "RegisterTouchpadCapableWindow"));
        }();
        return function;
    }

    GetPointerFrameTouchpadInfoFn getPointerFrameTouchpadInfoFn() {
        static const auto function = [] {
            const HMODULE user32 = GetModuleHandleW(L"user32.dll");
            if (!user32)
                return static_cast<GetPointerFrameTouchpadInfoFn>(nullptr);
            return reinterpret_cast<GetPointerFrameTouchpadInfoFn>(
                GetProcAddress(user32, "GetPointerFrameTouchpadInfo"));
        }();
        return function;
    }

    // The report descriptors in this project cap the pad at five contacts.
    constexpr UINT32 kMaxContacts = 5;
    // A longer gap between frames means the previous stroke ended without a
    // release this source could see.
    constexpr qint64 kStrokeGapMs = 120;
    // A frame that changes the span by less than this is jitter, not a pinch.
    constexpr double kZoomDeadZone = 0.002;

    // One device for every synthesized event: controllers key their stroke
    // bookkeeping on the device identity, and the device type is what tells
    // them these came from the pad rather than from a discrete mouse wheel. The
    // system id is arbitrary but unique, so it never merges with a real device.
    const QPointingDevice *touchpadDevice() {
        static const auto *device = new QPointingDevice(
            QStringLiteral("precision touchpad"), 0x50545050, QInputDevice::DeviceType::TouchPad,
            QPointingDevice::PointerType::Finger, QInputDevice::Capability::Position, 2, 0);
        return device;
    }

    class Source final : public QObject, public QAbstractNativeEventFilter {
    public:
        Source() {
            QApplication::instance()->installNativeEventFilter(this);
        }

        void addWidget(QWidget *widget) {
            if (!widget || m_widgets.contains(widget))
                return;
            m_widgets.append(widget);
            widget->installEventFilter(this);
            QWidget *window = widget->window();
            if (window != widget)
                window->installEventFilter(this);
            registerWindow(window);
        }

        bool nativeEventFilter(const QByteArray &eventType, void *message,
                               qintptr *result) override {
            if (!message || !eventType.startsWith("windows_"))
                return false;
            const auto *msg = static_cast<MSG *>(message);
            switch (msg->message) {
                case WM_POINTERDOWN:
                case WM_POINTERUPDATE:
                case WM_POINTERUP:
                    return handlePointer(msg);
                default:
                    return false;
            }
        }

    protected:
        bool eventFilter(QObject *watched, QEvent *event) override {
            if (event->type() == QEvent::Show || event->type() == QEvent::WinIdChange) {
                if (auto *widget = qobject_cast<QWidget *>(watched))
                    registerWindow(widget->window());
            }
            return false;
        }

    private:
        struct Stroke {
            bool active = false;
            QPointer<QWidget> target;
            EditorTouchpadMotion motion;
            // Wheel events carry whole pixels, and a slow pan moves the centroid
            // by less than one per frame: the remainder is carried so that
            // motion is not rounded away frame after frame.
            QPointF panRemainder;
            bool panBegun = false;
            bool zoomBegun = false;
            qint64 lastFrameMs = 0;
            UINT32 lastFrameId = 0;
        };

        // The pad reports its two-finger frames only to windows that asked for
        // them. Everything not consumed in that window is passed through, so
        // the platform's own scrolling of the rest of it is unchanged.
        void registerWindow(QWidget *window) {
            const auto function = registerTouchpadCapableWindowFn();
            if (!function || !window)
                return;
            const QWindow *handle = window->windowHandle();
            if (!handle)
                return;
            const HWND hwnd = reinterpret_cast<HWND>(handle->winId());
            if (!hwnd || m_registered.contains(hwnd))
                return;
            if (function(hwnd, TRUE))
                m_registered.append(hwnd);
        }

        // The view under the cursor. Resolving through the widget tree covers
        // both a native view widget and a plain scroll area whose contacts
        // arrive on the top level window.
        // Returns the widget that receives the synthesized events, or null when
        // the gesture is not over an editor view.
        //
        // The registered view is only the gate: wheel and native gesture events
        // reach it through the child that owns the input surface. For a scroll
        // area that child is the viewport, everywhere else it is the widget under
        // the cursor. Sending to the registered view directly leaves the event
        // ignored, which is why the delivery target is resolved separately.
        QWidget *targetWidget() const {
            QWidget *underCursor = QApplication::widgetAt(QCursor::pos());
            QWidget *owner = underCursor;
            while (owner && !m_widgets.contains(owner))
                owner = owner->parentWidget();
            if (!owner)
                return nullptr;
            if (auto *area = qobject_cast<QAbstractScrollArea *>(owner)) {
                if (QWidget *viewport = area->viewport())
                    return viewport;
            }
            return underCursor;
        }

        bool handlePointer(const MSG *msg) {
            const auto frameFunction = getPointerFrameTouchpadInfoFn();
            if (!frameFunction)
                return false;

            const UINT32 pointerId = GET_POINTERID_WPARAM(msg->wParam);
            POINTER_INPUT_TYPE type = PT_POINTER;
            if (!GetPointerType(pointerId, &type) || type != PT_TOUCHPAD)
                return false;

            POINTER_TOUCH_INFO contacts[kMaxContacts] = {};
            UINT32 count = kMaxContacts;
            if (!frameFunction(pointerId, &count, contacts))
                return false;

            if (count < 2) {
                // One contact left is the end of a two-finger gesture rather
                // than the start of cursor motion: consume the lift so the
                // platform does not turn it into a wheel step.
                const bool strokeWasActive = m_stroke.active;
                endStroke();
                return strokeWasActive;
            }

            const UINT32 frameId = contacts[0].pointerInfo.frameId;
            if (m_stroke.active && frameId == m_stroke.lastFrameId) {
                // Every contact of a frame arrives as its own message and each
                // of them carries the whole frame. One sample per frame is what
                // the motion tracker expects, so the rest are dropped here.
                return true;
            }

            QWidget *target = targetWidget();
            if (!target) {
                // The gesture did not start over an editor view, so the platform
                // keeps ownership of it.
                endStroke();
                return false;
            }

            const POINTER_INFO &first = contacts[0].pointerInfo;
            const POINTER_INFO &second = contacts[1].pointerInfo;
            const QPointF firstPosition(first.ptHimetricLocation.x, first.ptHimetricLocation.y);
            const QPointF secondPosition(second.ptHimetricLocation.x, second.ptHimetricLocation.y);

            const qint64 timestamp = m_clock.elapsed();
            if (m_stroke.active && timestamp - m_stroke.lastFrameMs > kStrokeGapMs)
                endStroke();
            if (!m_stroke.active) {
                m_stroke = Stroke{};
                m_stroke.active = true;
                m_stroke.target = target;
            }

            m_stroke.lastFrameMs = timestamp;
            m_stroke.lastFrameId = frameId;
            const auto delta = m_stroke.motion.update(firstPosition, secondPosition);
            if (delta)
                applyDelta(*delta);
            return true;
        }

        void applyDelta(const EditorTouchpadMotion::Delta &delta) {
            m_stroke.panRemainder += delta.pan;
            const QPoint pan = m_stroke.panRemainder.toPoint();
            m_stroke.panRemainder -= QPointF(pan);
            if (!pan.isNull()) {
                const auto phase = m_stroke.panBegun ? Qt::ScrollUpdate : Qt::ScrollBegin;
                m_stroke.panBegun = true;
                sendWheel(QPointF(pan), phase);
            }
            if (std::abs(delta.zoom - 1.0) < kZoomDeadZone)
                return;
            if (!m_stroke.zoomBegun) {
                m_stroke.zoomBegun = true;
                sendGesture(Qt::BeginNativeGesture, 0.0);
            }
            // QNativeGestureEvent carries the pinch as a relative change.
            sendGesture(Qt::ZoomNativeGesture, delta.zoom - 1.0);
        }

        void endStroke() {
            if (!m_stroke.active)
                return;
            if (m_stroke.panBegun)
                sendWheel(QPointF(), Qt::ScrollEnd);
            if (m_stroke.zoomBegun)
                sendGesture(Qt::EndNativeGesture, 0.0);
            m_stroke = Stroke{};
        }

        void sendWheel(const QPointF &pixelDelta, const Qt::ScrollPhase phase) {
            QWidget *target = m_stroke.target.data();
            if (!target)
                return;
            const QPoint global = QCursor::pos();
            const QPointF local(target->mapFromGlobal(global));
            QWheelEvent event(local, QPointF(global), pixelDelta.toPoint(), QPoint(), Qt::NoButton,
                              Qt::NoModifier, phase, false, Qt::MouseEventNotSynthesized,
                              touchpadDevice());
            QCoreApplication::sendEvent(target, &event);
        }

        void sendGesture(const Qt::NativeGestureType type, const double value) {
            QWidget *target = m_stroke.target.data();
            if (!target)
                return;
            const QPoint global = QCursor::pos();
            const QPointF local(target->mapFromGlobal(global));
            QNativeGestureEvent event(type, touchpadDevice(), 2, local, local, QPointF(global),
                                      value, QPointF());
            QCoreApplication::sendEvent(target, &event);
        }

        QList<QPointer<QWidget>> m_widgets;
        QList<HWND> m_registered;
        QElapsedTimer m_clock;
        Stroke m_stroke;
    };

    Source *source() {
        static auto *instance = new Source;
        return instance;
    }
} // namespace
#endif // Q_OS_WIN

namespace EditorTouchpadPointerSource {

    void addWidget(QWidget *widget) {
#ifdef Q_OS_WIN
        source()->addWidget(widget);
#else
        Q_UNUSED(widget)
#endif
    }

} // namespace EditorTouchpadPointerSource
