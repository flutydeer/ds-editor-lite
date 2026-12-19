#pragma once

#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QScreen>
#include <functional>

namespace WindowCapture {
    // Return original compositor bytes after the newly submitted scene becomes visible.
    QByteArray capturePresentedFrame(QQuickWindow &window,
                                     const std::function<QByteArray()> &readFrame, QString &reason);

    class PresentationMarker final : public QQuickPaintedItem {
    public:
        explicit PresentationMarker(QQuickItem &parent) : QQuickPaintedItem(&parent) {
            setSize({12, 6});
            setZ(1000);
        }

        bool presentIn(const QImage &frame) const {
            const auto dpr = window()->effectiveDevicePixelRatio();
            const auto a = (mapToScene(QPointF(3, 3)) * dpr).toPoint();
            const auto b = (mapToScene(QPointF(9, 3)) * dpr).toPoint();
            return matches(frame, a, first) && matches(frame, b, second);
        }

        // The native capture includes a title bar and compositor shadow around the client.
        bool presentInWindowFrame(const QImage &frame) const {
            const auto dpr = window()->effectiveDevicePixelRatio();
            const auto padding = frame.size() - window()->size() * dpr;
            const auto a = (mapToScene(QPointF(3, 3)) * dpr).toPoint();
            const auto b = (mapToScene(QPointF(9, 3)) * dpr).toPoint();
            for (int y = 0; y <= padding.height(); ++y) {
                for (int x = 0; x <= padding.width(); ++x) {
                    const QPoint offset(x, y);
                    if (matches(frame, offset + a, first) && matches(frame, offset + b, second))
                        return true;
                }
            }
            return false;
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
            return actual.alpha() >= 247 && qAbs(actual.red() - expected.red()) <= 8 &&
                   qAbs(actual.green() - expected.green()) <= 8 &&
                   qAbs(actual.blue() - expected.blue()) <= 8;
        }
        const QColor first{247, 9, 129}, second{11, 235, 69};
    };
}
