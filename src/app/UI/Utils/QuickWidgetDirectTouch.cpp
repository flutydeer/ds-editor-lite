#include "QuickWidgetDirectTouch.h"

#include <QApplication>
#include <QPointer>
#include <QQuickWidget>
#include <QTimer>
#include <QTouchEvent>
#include <QWindow>

namespace {
    // Cocoa registers the NSView for raw trackpad contacts if touch is enabled on entry.
    // Arm the widget only while Qt routes a direct screen press to it.
    class DirectTouchFilter final : public QObject {
    public:
        explicit DirectTouchFilter(QQuickWidget &scene) : QObject(&scene), m_scene(&scene) {
            qApp->installEventFilter(this);
        }

    private:
        bool eventFilter(QObject *watched, QEvent *event) override {
            if (event->type() != QEvent::TouchBegin || !m_scene)
                return false;
            if (watched == m_scene) {
                disarm();
                return false;
            }
            if (m_scene->testAttribute(Qt::WA_AcceptTouchEvents) || !m_scene->isVisible())
                return false;
            const auto *window = m_scene->window();
            if (watched != window->windowHandle())
                return false;
            const auto *touch = static_cast<QTouchEvent *>(event);
            if (touch->deviceType() != QInputDevice::DeviceType::TouchScreen || !touch->pointCount())
                return false;

            const auto point = window->mapFromGlobal(touch->points().constFirst().globalPosition());
            const auto *target = window->childAt(point);
            if (!target && QRectF(window->rect()).contains(point))
                target = window;
            if (target != m_scene)
                return false;

            m_armed = true;
            m_scene->setAttribute(Qt::WA_AcceptTouchEvents);
            // A popup can intercept the press before the widget receives TouchBegin.
            QTimer::singleShot(0, this, [this] { disarm(); });
            return false;
        }

        void disarm() {
            if (m_armed && m_scene) {
                m_scene->setAttribute(Qt::WA_AcceptTouchEvents, false);
                m_armed = false;
            }
        }

        QPointer<QQuickWidget> m_scene;
        bool m_armed = false;
    };
}

void enableQuickWidgetDirectTouch(QQuickWidget &scene) {
    new DirectTouchFilter(scene);
}
