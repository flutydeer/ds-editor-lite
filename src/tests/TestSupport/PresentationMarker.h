#pragma once

#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QScreen>

namespace TestSupport {
    class PresentationMarker final : public QQuickPaintedItem {
    public:
        explicit PresentationMarker(QQuickItem &parent) : QQuickPaintedItem(&parent) {
            setSize({12, 6});
            setZ(1000);
        }

        bool presentIn(const QImage &frame) const {
            const auto dpr = window()->effectiveDevicePixelRatio();
            return matches(frame, (mapToScene(QPointF(3, 3)) * dpr).toPoint(), first) &&
                   matches(frame, (mapToScene(QPointF(9, 3)) * dpr).toPoint(), second);
        }

        bool presentedOnScreen() const {
            if (!window() || !window()->isExposed())
                return false;
            const auto topLeft = mapToGlobal(QPointF()).toPoint();
            auto *screen = window()->screen();
            const auto point = topLeft - screen->geometry().topLeft();
            const auto frame = screen->grabWindow(0, point.x(), point.y(), 12, 6);
            const auto dpr = frame.devicePixelRatio();
            const auto image = frame.toImage();
            return matches(image, (QPointF(3, 3) * dpr).toPoint(), first) &&
                   matches(image, (QPointF(9, 3) * dpr).toPoint(), second);
        }

        void paint(QPainter *painter) override {
            painter->fillRect(0, 0, 6, 6, first);
            painter->fillRect(6, 0, 6, 6, second);
        }

    private:
        static bool matches(const QImage &frame, QPoint at, const QColor &expected) {
            if (!frame.rect().contains(at))
                return false;
            const auto actual = frame.pixelColor(at);
            return qAbs(actual.red() - expected.red()) <= 8 &&
                   qAbs(actual.green() - expected.green()) <= 8 &&
                   qAbs(actual.blue() - expected.blue()) <= 8;
        }
        const QColor first{247, 9, 129}, second{11, 235, 69};
    };
}
