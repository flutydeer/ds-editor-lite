#include "ScreenTextImage.h"

#include <private/qfontengine_p.h>
#include <private/qpaintengine_raster_p.h>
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
    Q_ASSERT(isNull() || format() == QImage::Format_RGB32);
}

ScreenTextImage::~ScreenTextImage() = default;

QPaintEngine *ScreenTextImage::paintEngine() const {
    return m_engine.get();
}
