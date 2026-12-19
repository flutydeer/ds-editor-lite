#include "PresentationMarker.h"

#include <QColorSpace>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QPointer>
#include <QScopeGuard>
#include <limits>

QByteArray WindowCapture::capturePresentedFrame(QQuickWindow &window,
                                                const std::function<QByteArray()> &readFrame,
                                                QString &reason) {
    const QPointer<QQuickWindow> target(&window);
    const auto size = window.size();
    const auto dpr = window.effectiveDevicePixelRatio();
    QPointer<PresentationMarker> marker = new PresentationMarker(*window.contentItem());
    const auto cleanup = qScopeGuard([&] { delete marker.data(); });
    marker->setZ(std::numeric_limits<qreal>::max());
    marker->setPosition(QPoint((window.width() - int(marker->width())) / 2,
                               (window.height() - int(marker->height())) / 2));
    window.update();

    // A swap queues a drawable. The window server can still return a previous page
    // with the same dimensions. Observe both the appearance and the disappearance
    // of the marker in the same capture source before accepting the image.
    bool seen = false;
    const QDeadlineTimer deadline(3000);
    const auto ready = [&] {
        return marker && target && target->isExposed() && target->size() == size &&
               target->effectiveDevicePixelRatio() == dpr;
    };
    do {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        if (!ready())
            break;
        const auto png = readFrame();
        if (!ready())
            break;
        if (png.isEmpty())
            return {};
        auto image = QImage::fromData(png, "PNG");
        if (image.isNull()) {
            reason = QStringLiteral("Could not decode the compositor frame");
            return {};
        }
        bool visible = marker->presentInWindowFrame(image);
        if (!visible && image.colorSpace().isValid() && image.colorSpace() != QColorSpace::SRgb) {
            image.convertToColorSpace(QColorSpace::SRgb);
            visible = marker->presentInWindowFrame(image);
        }
        if (seen && !visible)
            return png;
        if (!seen && visible) {
            seen = true;
            marker->setVisible(false);
            target->update();
        }
    } while (!deadline.hasExpired());
    if (!ready())
        reason = QStringLiteral("Window changed during compositor capture");
    else
        reason = seen ? QStringLiteral("Compositor still shows the presentation marker")
                      : QStringLiteral("Compositor did not present the marked frame");
    return {};
}
