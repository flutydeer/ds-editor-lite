#include <lite/GUI/Utils/ImageUtils.h>

#include <QPainter>

Q_GUI_EXPORT extern void qt_blurImage(QPainter *p, QImage &blurImage, qreal radius, bool quality,
                                      bool alphaOnly, int transposed = 0);

QImage ImageUtils::blurredAlpha(QImage mask, qreal radius, const QColor &color) {
    QImage result(mask.size(), QImage::Format_ARGB32_Premultiplied);
    result.setDevicePixelRatio(mask.devicePixelRatio());
    result.fill(Qt::transparent);
    QPainter painter(&result);
    qt_blurImage(&painter, mask, radius, false, true);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(QRectF(QPointF(), result.deviceIndependentSize()), color);
    painter.end();
    return result;
}

QPixmap ImageUtils::gaussianBlur(const QPixmap &pixmap, const int blurRadius, double brightFactor,
                                 QSize blurPicSize) {
    QImage image = pixmap.toImage();
    QPixmap dst(image.size());
    QPainter painter(&dst);
    qt_blurImage(&painter, image, blurRadius, true, false);
    return dst;
}
