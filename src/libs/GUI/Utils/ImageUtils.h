#ifndef IMAGEUTILS_H
#define IMAGEUTILS_H

#include <QPixmap>
#include <QImage>

// #include <opencv2/opencv.hpp>

class ImageUtils {
public:
    static QImage blurredAlpha(QImage mask, qreal radius, const QColor &color);
    static QPixmap gaussianBlur(const QPixmap &pixmap, int blurRadius = 18,
                                double brightFactor = 1.0, QSize blurPicSize = QSize());
};



#endif // IMAGEUTILS_H
