#include "EditorPointerUtils.h"

#include "Global/AppGlobal.h"

#include <QGuiApplication>
#include <QPointerEvent>
#include <QQuickItem>

namespace {
    // Nesting is possible in principle (a queued context menu opening while a
    // second view still holds a stream), so these are counters rather than
    // flags.
    int g_touchStreamDepth = 0;
    int g_penStreamDepth = 0;
    int g_penEraseIntentDepth = 0;
    bool g_touchAffordance = false;
}

namespace EditorPointer {

    bool isTouchDevice(const QPointerEvent *event) {
        if (!event)
            return false;
        const auto *device = event->pointingDevice();
        if (!device)
            return false;
        // Fingers only. A touchpad is not a finger: its events belong to the
        // wheel and native gesture path and must never enter the touch
        // gesture layer.
        return device->type() == QInputDevice::DeviceType::TouchScreen;
    }

    bool isPenDevice(const QPointerEvent *event) {
        if (!event)
            return false;
        const auto *device = event->pointingDevice();
        if (!device)
            return false;
        const auto type = device->type();
        return type == QInputDevice::DeviceType::Stylus ||
               type == QInputDevice::DeviceType::Airbrush ||
               type == QInputDevice::DeviceType::Puck;
    }

    void sendSyntheticMouse(QQuickItem *surface, const QPointingDevice *device, QEvent::Type type,
                            const QPointF &position, Qt::MouseButton button,
                            Qt::MouseButtons buttons) {
        if (!surface)
            return;
        QMouseEvent event(type, position, surface->mapToScene(position),
                          surface->mapToGlobal(position), button, buttons,
                          QGuiApplication::keyboardModifiers(),
                          device ? device : QPointingDevice::primaryPointingDevice());
        QCoreApplication::sendEvent(surface, &event);
    }

    void postContextMenu(QQuickItem *surface, const QPointF &position) {
        if (!surface)
            return;
        // Finish the pointer stream before a popup takes the grab. Quick delivers
        // context menu positions in scene coordinates even to nested items.
        QCoreApplication::postEvent(
            surface, new QContextMenuEvent(QContextMenuEvent::Other,
                                           surface->mapToScene(position).toPoint(),
                                           surface->mapToGlobal(position).toPoint(),
                                           QGuiApplication::keyboardModifiers()));
    }

    bool isTouchStreamActive() {
        return g_touchStreamDepth > 0;
    }

    void beginTouchStream() {
        ++g_touchStreamDepth;
    }

    void endTouchStream() {
        if (g_touchStreamDepth > 0)
            --g_touchStreamDepth;
    }

    bool isPenStreamActive() {
        return g_penStreamDepth > 0;
    }

    void beginPenStream() {
        ++g_penStreamDepth;
    }

    void endPenStream() {
        if (g_penStreamDepth > 0)
            --g_penStreamDepth;
    }

    bool isPenEraseIntentActive() {
        return g_penEraseIntentDepth > 0;
    }

    void beginPenEraseIntent() {
        ++g_penEraseIntentDepth;
    }

    void endPenEraseIntent() {
        if (g_penEraseIntentDepth > 0)
            --g_penEraseIntentDepth;
    }

    bool isPointerPressed() {
        return QGuiApplication::mouseButtons() != Qt::NoButton || isTouchStreamActive() ||
               isPenStreamActive();
    }

    bool touchAffordanceActive() {
        return g_touchAffordance;
    }

    void latchTouchAffordance() {
        g_touchAffordance = true;
    }

    void clearTouchAffordance() {
        g_touchAffordance = false;
    }

    double resizeTolerance() {
        return resizeTolerance(AppGlobal::resizeTolerance);
    }

    double resizeTolerance(const double baseTolerance) {
        return isTouchStreamActive() ? baseTolerance * touchToleranceScale : baseTolerance;
    }

}
