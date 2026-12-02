#pragma once

#include <QImage>
#include <memory>

// An opaque glyph surface that uses the display font's native channel coverage.
class ScreenTextImage final : public QImage {
public:
    explicit ScreenTextImage(QImage pixels);
    ~ScreenTextImage() override;
    QPaintEngine *paintEngine() const override;

private:
    std::unique_ptr<QPaintEngine> m_engine;
};
