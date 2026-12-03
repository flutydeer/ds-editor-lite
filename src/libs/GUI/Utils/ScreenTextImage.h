#pragma once

#include <QImage>
#include <memory>

// A raster glyph surface that uses the display font's native channel coverage.
class ScreenTextImage final : public QImage {
public:
    explicit ScreenTextImage(QImage pixels);
    ~ScreenTextImage() override;
    QPaintEngine *paintEngine() const override;
    static void drawText(QPainter &painter, const QRectF &rect, Qt::Alignment alignment,
                         const QString &text, bool screenMaskOnAlpha = false, QColor backdrop = {});

private:
    std::unique_ptr<QPaintEngine> m_engine;
};
