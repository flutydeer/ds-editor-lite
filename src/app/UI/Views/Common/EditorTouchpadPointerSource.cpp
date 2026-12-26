#include "EditorTouchpadPointerSource.h"

#include "EditorTouchpadFrame.h"
#include "EditorTouchpadGestureLock.h"
#include "EditorTouchpadMotion.h"

#ifdef Q_OS_WIN
#  include <QAbstractNativeEventFilter>
#  include <QCursor>
#  include <QDebug>
#  include <QElapsedTimer>
#  include <QGuiApplication>
#  include <QHash>
#  include <QNativeGestureEvent>
#  include <QPlatformSurfaceEvent>
#  include <QPointer>
#  include <QPointingDevice>
#  include <QQuickItem>
#  include <QQuickWindow>
#  include <QSet>
#  include <QWheelEvent>

#  include <windows.h>

#  include <interactioncontext.h>

#  include <algorithm>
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

    // Interaction Context is the system gesture recogniser. Its first generation
    // entry points are exported by name from NInput.dll and are linked through
    // ninput.lib. A pad the recogniser does not report falls back to the contact
    // tracker in EditorTouchpadMotion.
    //
    // The touchpad specific variants, ProcessPointerFramesInteractionContext2 and
    // BufferPointerPacketsInteractionContext2, are the documented entry points for
    // pad input. They would carry the contact geometry of POINTER_TYPE_INFO, but
    // they ship as unnamed ordinals 2507 and 2508, are declared by no installed SDK
    // header and are absent from ninput.lib, so they cannot be linked. They are the
    // upgrade path once a pad that reports contact area is available to compare
    // against.

    constexpr UINT32 kHimetricUnits = 0;

    // The report descriptors in this project cap the pad at five contacts.
    constexpr UINT32 kMaxContacts = 5;
    // A longer gap between frames means the previous stroke ended without a
    // release this source could see.
    constexpr qint64 kStrokeGapMs = 120;
    // A frame that changes the span by less than this is jitter, not a pinch.
    constexpr double kZoomDeadZone = 0.002;
    // Contacts that travel this far, in himetric units, without a single output
    // from the recogniser mean it does not understand this pad.
    constexpr double kUnrecognisedTravelUnits = 150.0;
    // Frames the recogniser may stay silent while the contacts move before the
    // device is called unrecognised. Six frames are about a tenth of a second.
    constexpr int kUnrecognisedFrames = 6;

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

    // Axis of the pinch in flight. The controller reads it while it applies the
    // native gesture events this source sends, so the two never disagree.
    Qt::Orientations &strokeZoomAxes() {
        static Qt::Orientations axes;
        return axes;
    }

    class Source final : public QObject, public QAbstractNativeEventFilter {
    public:
        Source() {
            // Frame timestamps are measured from here, and an unstarted
            // QElapsedTimer has no defined value.
            m_clock.start();
            qGuiApp->installNativeEventFilter(this);
        }

        ~Source() override { releaseInteraction(); }

        void addSurface(QQuickItem *surface, bool scrollArea) {
            if (!surface || m_surfaces.contains(surface))
                return;
            m_surfaces.insert(surface);
            if (scrollArea)
                m_scrollAreas.insert(surface);
            connect(surface, &QQuickItem::windowChanged, this, &Source::watchWindow);
            connect(surface, &QObject::destroyed, this, [this, surface] {
                m_surfaces.remove(surface);
                m_scrollAreas.remove(surface);
                refreshRegistrations();
            });
            watchWindow(surface->window());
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
                    if (!handlePointer(msg))
                        return false;
                    if (result)
                        *result = 0;
                    return true;
                default:
                    return false;
            }
        }

    protected:
        bool eventFilter(QObject *watched, QEvent *event) override {
            if (event->type() == QEvent::PlatformSurface) {
                auto *window = static_cast<QWindow *>(watched);
                const auto type = static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType();
                if (type == QPlatformSurfaceEvent::SurfaceCreated)
                    refreshRegistrations();
                else
                    m_windows[window] = nullptr;
            }
            return false;
        }

    private:
        // Interaction Context, created on first use and reused by every stroke.
        // Each stroke starts with a reset, so the accumulated transform of the
        // previous one cannot leak into the next.
        struct Interaction {
            HINTERACTIONCONTEXT context = nullptr;

            [[nodiscard]] bool available() const {
                return context != nullptr;
            }
        };

        struct Stroke {
            bool active = false;
            QPointer<QQuickItem> target;
            HWND window = nullptr;
            EditorTouchpadMotion motion;
            EditorTouchpadGestureLock::Lock lock;
            // Frames the recogniser reported on. A stroke that moves the contacts
            // without producing any means this pad is not one it understands.
            int interactionOutputs = 0;
            QPointF startFirst;
            QPointF startSecond;
            // Wheel events carry whole pixels, and a slow pan moves the centroid
            // by less than one per frame: the remainder is carried so that
            // motion is not rounded away frame after frame.
            QPointF panRemainder;
            bool panBegun = false;
            bool zoomBegun = false;
            qint64 lastFrameMs = 0;
            UINT32 lastFrameId = 0;
        };

        void watchWindow(QQuickWindow *window) {
            if (window && !m_windows.contains(window)) {
                m_windows.insert(window, nullptr);
                window->installEventFilter(this);
                connect(window, &QObject::destroyed, this, [this, window] {
                    m_windows.remove(window);
                });
            }
            refreshRegistrations();
        }

        void refreshRegistrations() {
            QSet<QWindow *> needed;
            for (const auto *surface : m_surfaces)
                needed.insert(surface->window());
            for (auto it = m_windows.begin(); it != m_windows.end(); ++it) {
                auto *window = it.key();
                HWND &registered = it.value();
                if (!needed.contains(window) && registered) {
                    registerTouchpadCapableWindowFn()(registered, FALSE);
                    registered = nullptr;
                } else if (needed.contains(window) && !registered && window->handle()) {
                    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
                    if (registerTouchpadCapableWindowFn()(hwnd, TRUE))
                        registered = hwnd;
                }
            }
        }

        QQuickItem *inputItemAt(QQuickItem *item, const QPointF &scene) const {
            if (!item->isVisible() || !item->isEnabled())
                return nullptr;
            const bool inside = item->contains(item->mapFromScene(scene));
            if (!inside && item->clip())
                return nullptr;
            if (inside && m_surfaces.contains(item))
                return item;
            const bool accepts = inside && (item->acceptedMouseButtons() || item->acceptTouchEvents());
            auto children = item->childItems();
            std::stable_sort(children.begin(), children.end(),
                             [](auto *a, auto *b) { return a->z() < b->z(); });
            for (auto child = children.crbegin(); child != children.crend(); ++child) {
                if (accepts && (*child)->z() < 0)
                    break;
                if (auto *hit = inputItemAt(*child, scene))
                    return hit;
            }
            return accepts ? item : nullptr;
        }

        QQuickItem *targetSurface(HWND hwnd) const {
            const QPoint global = QCursor::pos();
            auto *window = qobject_cast<QQuickWindow *>(QGuiApplication::topLevelAt(global));
            if (!window || m_windows.value(window) != hwnd || !IsWindowEnabled(hwnd))
                return nullptr;
            // Decorative items can cover a canvas without owning pointer input.
            const auto scene = window->mapFromGlobal(global);
            // Most of an editor window is controls outside any canvas.
            if (std::none_of(m_surfaces.cbegin(), m_surfaces.cend(), [&](const QQuickItem *item) {
                    return item->window() == window && item->isVisible() && item->isEnabled() &&
                           item->contains(item->mapFromScene(scene));
                }))
                return nullptr;
            auto *hit = inputItemAt(window->contentItem(), scene);
            return m_surfaces.contains(hit) ? hit : nullptr;
        }

        QQuickItem *strokeTarget() const {
            auto *target = m_stroke.target.data();
            if (!target || !target->isVisible() || !target->isEnabled() ||
                m_windows.value(target->window()) != m_stroke.window)
                return nullptr;
            return target;
        }

        bool handlePointer(const MSG *msg) {
            const auto frameFunction = getPointerFrameTouchpadInfoFn();
            if (!msg->hwnd || !m_windows.key(msg->hwnd))
                return false;

            const UINT32 pointerId = GET_POINTERID_WPARAM(msg->wParam);
            POINTER_INPUT_TYPE type = PT_POINTER;
            if (!GetPointerType(pointerId, &type) || type != PT_TOUCHPAD)
                return false;

            POINTER_TOUCH_INFO contacts[kMaxContacts] = {};
            UINT32 count = kMaxContacts;
            if (!frameFunction(pointerId, &count, contacts) || count == 0 || count > kMaxContacts)
                return false;

            const UINT32 frameId = contacts[0].pointerInfo.frameId;
            const auto packetTime = contacts[0].pointerInfo.dwTime;
            const qint64 timestamp = packetTime ? packetTime : m_clock.elapsed();
            if (m_endedFrameId != 0 && frameId == m_endedFrameId) {
                // A report reaches the window once per contact, so the messages
                // that follow the report which ended the stroke belong to that
                // same report and are consumed with it.
                return true;
            }

            // A contact that lifted stays in this report with POINTER_FLAG_UP
            // set, so the record count still names the fingers that just left.
            EditorTouchpadFrame::Contact frameContacts[kMaxContacts];
            for (UINT32 index = 0; index < count; ++index) {
                const POINTER_INFO &info = contacts[index].pointerInfo;
                frameContacts[index].position =
                    QPointF(info.ptHimetricLocation.x, info.ptHimetricLocation.y);
                frameContacts[index].down = (info.pointerFlags & POINTER_FLAG_UP) == 0;
            }

            int firstIndex = 0;
            int secondIndex = 0;
            if (!EditorTouchpadFrame::livePair(frameContacts, int(count), firstIndex,
                                               secondIndex)) {
                // Fewer than two fingers are down, which is the end of a
                // two-finger gesture rather than the start of cursor motion.
                // Both fingers can lift in one report, so this is also the frame
                // that ends a stroke whose contacts left together, and ending it
                // there is what lets the controller start the glide. The lift is
                // consumed so the platform does not turn it into a wheel step.
                const bool strokeWasActive = m_stroke.active;
                if (strokeWasActive)
                    m_endedFrameId = frameId;
                endStroke(timestamp);
                return strokeWasActive;
            }

            if (m_stroke.active && frameId == m_stroke.lastFrameId) {
                // Every contact of a frame arrives as its own message and each
                // of them carries the whole frame. One sample per frame is what
                // the motion tracker expects, so the rest are dropped here.
                return true;
            }

            const POINTER_INFO &first = contacts[firstIndex].pointerInfo;
            const POINTER_INFO &second = contacts[secondIndex].pointerInfo;
            const QPointF &firstPosition = frameContacts[firstIndex].position;
            const QPointF &secondPosition = frameContacts[secondIndex].position;

            if (m_stroke.active &&
                (timestamp - m_stroke.lastFrameMs > kStrokeGapMs ||
                 m_stroke.window != msg->hwnd || !strokeTarget()))
                endStroke(timestamp);
            if (!m_stroke.active) {
                auto *target = targetSurface(msg->hwnd);
                if (!target)
                    return false;
                m_stroke = Stroke{};
                m_stroke.active = true;
                m_stroke.target = target;
                m_stroke.window = msg->hwnd;
                m_stroke.startFirst = firstPosition;
                m_stroke.startSecond = secondPosition;
                beginStrokeInteraction();
            }

            m_stroke.lastFrameMs = timestamp;
            m_stroke.lastFrameId = frameId;
            if (m_interaction.available()) {
                feedInteraction(first, second);
                return true;
            }
            const auto delta = m_stroke.motion.update(firstPosition, secondPosition);
            if (delta)
                applyDelta(*delta);
            return true;
        }

        bool ensureInteraction() {
            if (m_interactionRejected)
                return false;
            if (m_interaction.context)
                return true;

            if (FAILED(CreateInteractionContext(&m_interaction.context))) {
                m_interaction.context = nullptr;
                qWarning() << "Interaction Context is unavailable, touchpad gestures fall back to"
                              " contact tracking";
                return false;
            }

            // Rails and translation inertia come from the recogniser, which keeps
            // them in step with the system touchpad settings. Scaling inertia is
            // deliberately not configured: a pinch ends with the fingers, and the
            // wheel controller glides pans itself, so two momentums would fight.
            const INTERACTION_CONTEXT_CONFIGURATION configuration{
                INTERACTION_ID_MANIPULATION,
                INTERACTION_CONFIGURATION_FLAG_MANIPULATION |
                    INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_X |
                    INTERACTION_CONFIGURATION_FLAG_MANIPULATION_TRANSLATION_Y |
                    INTERACTION_CONFIGURATION_FLAG_MANIPULATION_SCALING |
                    INTERACTION_CONFIGURATION_FLAG_MANIPULATION_RAILS_X |
                    INTERACTION_CONFIGURATION_FLAG_MANIPULATION_RAILS_Y};
            SetInteractionConfigurationInteractionContext(m_interaction.context, 1, &configuration);
            // Himetric keeps the recogniser in the units the pad reports, and
            // unfiltered pointers let every contact frame through without being
            // registered one by one.
            SetPropertyInteractionContext(m_interaction.context,
                                          INTERACTION_CONTEXT_PROPERTY_MEASUREMENT_UNITS,
                                          kHimetricUnits);
            SetPropertyInteractionContext(m_interaction.context,
                                          INTERACTION_CONTEXT_PROPERTY_FILTER_POINTERS, FALSE);
            RegisterOutputCallbackInteractionContext(m_interaction.context,
                                                     &Source::interactionOutput, this);
            return true;
        }

        void releaseInteraction() {
            if (m_interaction.context)
                DestroyInteractionContext(m_interaction.context);
            m_interaction.context = nullptr;
        }

        void beginStrokeInteraction() {
            m_framesWithoutOutput = 0;
            if (ensureInteraction())
                ResetInteractionContext(m_interaction.context);
            if (m_interaction.available())
                m_stroke.lock.begin();
        }

        // A recogniser that reports nothing while the contacts are clearly moving
        // does not understand this device. Detection happens mid stroke rather than
        // at the end of one, so the same stroke keeps working through the contact
        // tracker instead of leaving the gesture dead.
        void rejectInteraction(const POINTER_INFO &contact) {
            if (m_interactionRejected)
                return;
            m_interactionRejected = true;
            releaseInteraction();
            qWarning() << "The interaction recogniser reports nothing for this touchpad, gestures"
                          " fall back to contact tracking. Contact flags"
                       << Qt::hex << contact.pointerFlags << "type" << contact.pointerType
                       << "frames" << m_framesWithoutOutput;
        }

        void feedInteraction(const POINTER_INFO &first, const POINTER_INFO &second) {
            const POINTER_INFO frame[2]{first, second};
            const int before = m_stroke.interactionOutputs;
            if (ProcessPointerFramesInteractionContext(m_interaction.context, 1, 2, frame) !=
                S_OK) {
                rejectInteraction(first);
                return;
            }
            m_framesWithoutOutput =
                m_stroke.interactionOutputs == before ? m_framesWithoutOutput + 1 : 0;

            const QPointF firstTravel(first.ptHimetricLocation.x - m_stroke.startFirst.x(),
                                      first.ptHimetricLocation.y - m_stroke.startFirst.y());
            const QPointF secondTravel(second.ptHimetricLocation.x - m_stroke.startSecond.x(),
                                       second.ptHimetricLocation.y - m_stroke.startSecond.y());
            const double travel = firstTravel.manhattanLength() + secondTravel.manhattanLength();
            if (m_framesWithoutOutput >= kUnrecognisedFrames && travel > kUnrecognisedTravelUnits)
                rejectInteraction(first);
        }

        static void CALLBACK interactionOutput(void *clientData,
                                               const INTERACTION_CONTEXT_OUTPUT *output) {
            auto *source = static_cast<Source *>(clientData);
            if (source && output)
                source->handleInteractionOutput(*output);
        }

        void handleInteractionOutput(const INTERACTION_CONTEXT_OUTPUT &output) {
            if (!m_stroke.active || output.interactionId != INTERACTION_ID_MANIPULATION)
                return;
            ++m_stroke.interactionOutputs;

            // The recogniser reports a cumulative transform per interaction, so the
            // tracker sees the total and derives each frame's share itself.
            const auto &manipulation = output.arguments.manipulation;
            EditorTouchpadGestureLock::Frame frame;
            frame.translationX = manipulation.cumulative.translationX;
            frame.translationY = manipulation.cumulative.translationY;
            frame.scale = manipulation.cumulative.scale;
            frame.inertia = (output.interactionFlags & INTERACTION_FLAG_INERTIA) != 0;

            const auto step = m_stroke.lock.update(frame);
            if (step.endScroll) {
                sendWheel(QPointF(), Qt::ScrollEnd);
                m_stroke.panBegun = false;
            }
            EditorTouchpadMotion::Delta delta;
            delta.pan = step.pan * EditorTouchpadMotion::kPixelsPerContactUnit;
            delta.zoom = step.zoom;
            // The recogniser reports one scale without saying which axis it acts on,
            // so a pad pinch through it scales both.
            delta.axes = Qt::Horizontal | Qt::Vertical;
            applyDelta(delta);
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
            strokeZoomAxes() = delta.axes;
            if (!m_stroke.zoomBegun) {
                m_stroke.zoomBegun = true;
                sendGesture(Qt::BeginNativeGesture, 0.0);
            }
            // QNativeGestureEvent carries the pinch as a relative change.
            sendGesture(Qt::ZoomNativeGesture, delta.zoom - 1.0);
        }

        void endStroke(qint64 timestamp) {
            if (!m_stroke.active)
                return;
            m_stroke.lastFrameMs = timestamp;
            if (m_stroke.panBegun)
                sendWheel(QPointF(), Qt::ScrollEnd);
            if (m_stroke.zoomBegun)
                sendGesture(Qt::EndNativeGesture, 0.0);
            strokeZoomAxes() = {};
            m_stroke = Stroke{};
        }

        void sendWheel(const QPointF &pixelDelta, const Qt::ScrollPhase phase) {
            auto *target = strokeTarget();
            if (!target)
                return;
            const QPoint global = QCursor::pos();
            const bool throughWindow = m_scrollAreas.contains(target);
            const QPointF local = throughWindow ? target->window()->mapFromGlobal(global)
                                                : target->mapFromGlobal(global);
            // Quick discards angle-less ScrollUpdate events after an accepted
            // wheel as compatibility duplicates. Provide both deltas for window
            // delivery, as native touchpads do. Pixel scrolling uses only pixels.
            const auto pixels = pixelDelta.toPoint();
            const auto angles = throughWindow ? pixels * 2 : QPoint();
            QWheelEvent event(local, QPointF(global), pixels, angles, Qt::NoButton, Qt::NoModifier,
                              phase, false, Qt::MouseEventNotSynthesized, touchpadDevice());
            event.setTimestamp(m_stroke.lastFrameMs);
            if (throughWindow)
                QCoreApplication::sendEvent(target->window(), &event);
            else
                QCoreApplication::sendEvent(target, &event);
        }

        void sendGesture(const Qt::NativeGestureType type, const double value) {
            auto *target = strokeTarget();
            if (!target)
                return;
            const QPoint global = QCursor::pos();
            const QPointF local(target->mapFromGlobal(global));
            QNativeGestureEvent event(type, touchpadDevice(), 2, local, target->mapToScene(local),
                                      QPointF(global), value, QPointF());
            QCoreApplication::sendEvent(target, &event);
        }

        QSet<QQuickItem *> m_surfaces;
        QSet<QQuickItem *> m_scrollAreas;
        QHash<QWindow *, HWND> m_windows;
        QElapsedTimer m_clock;
        // Frame that ended the last stroke this source owned. The remaining
        // messages of that frame are consumed with it. Zero is no frame, since
        // frame ids start at one.
        UINT32 m_endedFrameId = 0;
        Stroke m_stroke;
        Interaction m_interaction;
        // Sessions remember a pad the recogniser never reports on, so no stroke
        // pays for rediscovering it.
        bool m_interactionRejected = false;
        int m_framesWithoutOutput = 0;
    };

    Source *source() {
        static Source instance;
        return &instance;
    }
} // namespace
#endif // Q_OS_WIN

namespace EditorTouchpadPointerSource {

    static void registerSurface(QQuickItem *surface, bool scrollArea) {
#ifdef Q_OS_WIN
        if (qGuiApp && QGuiApplication::platformName() == QStringLiteral("windows") &&
            registerTouchpadCapableWindowFn() && getPointerFrameTouchpadInfoFn())
            source()->addSurface(surface, scrollArea);
#else
        Q_UNUSED(surface)
        Q_UNUSED(scrollArea)
#endif
    }

    void addSurface(QQuickItem *surface) {
        registerSurface(surface, false);
    }

    void addScrollArea(QQuickItem *viewport) {
        registerSurface(viewport, true);
    }

    const QPointingDevice *deviceIdentity() {
#ifdef Q_OS_WIN
        return touchpadDevice();
#else
        return nullptr;
#endif
    }

    Qt::Orientations currentZoomAxes() {
#ifdef Q_OS_WIN
        const Qt::Orientations axes = strokeZoomAxes();
        return axes ? axes : Qt::Orientations{Qt::Horizontal | Qt::Vertical};
#else
        return Qt::Horizontal | Qt::Vertical;
#endif
    }

} // namespace EditorTouchpadPointerSource
