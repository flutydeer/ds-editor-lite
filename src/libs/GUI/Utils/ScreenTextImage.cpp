#include "ScreenTextImage.h"

#include <private/qfontengine_p.h>
#include <private/qpaintengine_raster_p.h>
#include <QPixmap>
#include <algorithm>
#include <utility>

namespace {
    class ScreenTextEngine final : public QRasterPaintEngine {
    public:
        using QRasterPaintEngine::QRasterPaintEngine;

        bool drawCachedGlyphs(int count, const glyph_t *glyphs, const QFixedPoint *positions,
                              QFontEngine *font) override {
            // Internally cached FreeType faces request grayscale masks on an image.
            // The atlas will be shown on a screen, so use its configured LCD order.
            if (!font->hasInternalCaching() || font->glyphFormat != QFontEngine::Format_A32)
                return QRasterPaintEngine::drawCachedGlyphs(count, glyphs, positions, font);

            const auto vertical = font->supportsVerticalSubPixelPositions() &&
                                  state()->renderHints.testFlag(QPainter::VerticalSubpixelPositioning);
            const auto gamma = font->expectsGammaCorrectedBlending(QFontEngine::Format_A32);
            for (int i = 0; i < count; ++i) {
                const auto at = positions[i];
                auto phase = font->subPixelPositionFor(at);
                if (!vertical)
                    phase.y = 0;
                const auto *mask =
                    font->glyphData(glyphs[i], phase, QFontEngine::Format_A32, state()->matrix);
                if (!mask)
                    continue;
                if (mask->format != QFontEngine::Format_A32) {
                    QRasterPaintEngine::drawCachedGlyphs(1, glyphs + i, positions + i, font);
                    continue;
                }
                const int baseline = vertical ? qFloor(at.y) : qRound(at.y);
                alphaPenBlt(mask->data, mask->width * 4, 32, qFloor(at.x) + mask->x,
                            baseline - mask->y, mask->width, mask->height, gamma);
            }
            return true;
        }
    };
}

ScreenTextImage::ScreenTextImage(QImage pixels)
    : QImage(std::move(pixels)), m_engine(std::make_unique<ScreenTextEngine>(this)) {
    Q_ASSERT(isNull() || format() == QImage::Format_RGB32 ||
             format() == QImage::Format_ARGB32_Premultiplied);
}

ScreenTextImage::~ScreenTextImage() = default;

QPaintEngine *ScreenTextImage::paintEngine() const {
    return m_engine.get();
}

void ScreenTextImage::drawText(QPainter &painter, const QRectF &rect, Qt::Alignment alignment,
                               const QString &text, bool screenMaskOnAlpha, QColor backdrop) {
    const auto *device = painter.device();
    const auto transform = painter.deviceTransform();
    const bool image = device->devType() == QInternal::Image;
    const bool pixmap = device->devType() == QInternal::Pixmap &&
                        painter.paintEngine()->type() == QPaintEngine::Raster;
    if ((!image && !pixmap) || transform.type() > QTransform::TxScale ||
        !transform.isInvertible()) {
        painter.drawText(rect, alignment, text);
        return;
    }
    const auto bounds = painter.boundingRect(rect, alignment, text).adjusted(-1, -1, 1, 1);
    if (painter.hasClipping() && !painter.clipBoundingRect().intersects(bounds))
        return;
    const auto pixels = transform.mapRect(bounds).toAlignedRect().intersected(
        {0, 0, device->width(), device->height()});
    if (pixels.isEmpty())
        return;

    // LCD glyphs need the actual opaque backdrop. A translucent edge must keep
    // its alpha until the scene graph composites it with the item underneath.
    auto patch = image ? static_cast<const QImage *>(device)->copy(pixels)
                       : static_cast<const QPixmap *>(device)->copy(pixels).toImage();
    if (patch.isNull()) {
        painter.drawText(rect, alignment, text);
        return;
    }
    QImage opaqueBackground;
    patch.setDevicePixelRatio(1);
    if (patch.hasAlphaChannel()) {
        patch.convertTo(QImage::Format_ARGB32_Premultiplied);
        // Screen controls average the native RGB coverage on a transparent layer.
        // The raster engine can do that directly when this format retains its alpha.
        for (int y = 0; !screenMaskOnAlpha && y < patch.height(); ++y) {
            const auto *row = reinterpret_cast<const QRgb *>(patch.constScanLine(y));
            if (std::any_of(row, row + patch.width(),
                            [](QRgb pixel) { return qAlpha(pixel) != 255; })) {
                if (!backdrop.isValid() || backdrop.alpha() != 255) {
                    painter.drawText(rect, alignment, text);
                    return;
                }
                opaqueBackground = QImage(pixels.size(), QImage::Format_RGB32);
                opaqueBackground.fill(backdrop);
                QPainter compose(&opaqueBackground);
                compose.drawImage(QPoint(), patch);
                compose.end();
                patch = opaqueBackground;
                break;
            }
        }
    }
    if (!screenMaskOnAlpha || !patch.hasAlphaChannel())
        patch.convertTo(QImage::Format_RGB32);
    ScreenTextImage label(std::move(patch));
    label.setDevicePixelRatio(1);
    QPainter brush(&label);
    brush.setRenderHints(painter.renderHints());
    brush.setFont(painter.font());
    brush.setPen(painter.pen());
    brush.setTransform(transform * QTransform::fromTranslate(-pixels.x(), -pixels.y()));
    brush.drawText(rect, alignment, text);
    brush.end();
    const auto destination = transform.inverted().mapRect(QRectF(pixels));
    if (opaqueBackground.isNull()) {
        const auto composition = painter.compositionMode();
        if (screenMaskOnAlpha)
            painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage(destination, label);
        if (screenMaskOnAlpha)
            painter.setCompositionMode(composition);
        return;
    }
    // The pixels between glyphs still belong to the layers behind this item.
    QImage ink(label.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < ink.height(); ++y) {
        const auto *base = reinterpret_cast<const QRgb *>(opaqueBackground.constScanLine(y));
        const auto *textRow = reinterpret_cast<const QRgb *>(label.constScanLine(y));
        auto *row = reinterpret_cast<QRgb *>(ink.scanLine(y));
        for (int x = 0; x < ink.width(); ++x)
            row[x] = textRow[x] == base[x] ? 0 : textRow[x];
    }
    painter.drawImage(destination, ink);
}
