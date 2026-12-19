#pragma once

#include <QColor>
#include <QImage>

namespace TestSupport {
    // Allow for quantization when the backend composites into the window surface.
    inline bool nearColor(QRgb pixel, const QColor &expected, int tolerance = 3) {
        return qAbs(qRed(pixel) - expected.red()) <= tolerance &&
               qAbs(qGreen(pixel) - expected.green()) <= tolerance &&
               qAbs(qBlue(pixel) - expected.blue()) <= tolerance;
    }

    inline int countColor(const QImage &image, const QColor &color, int tolerance = 3) {
        if (image.isNull() || !color.isValid())
            return 0;
        const auto rgb = image.convertToFormat(QImage::Format_RGB32);
        int count = 0;
        for (int y = 0; y < rgb.height(); ++y) {
            const auto *row = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
            for (int x = 0; x < rgb.width(); ++x)
                count += nearColor(row[x], color, tolerance);
        }
        return count;
    }
}
