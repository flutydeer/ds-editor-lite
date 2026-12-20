#pragma once

#include <QColor>
#include <QPointF>

class QPainter;
class ThemeManager;
enum class PitchDisplayMode;

struct AnchorStyle {
    static constexpr qreal strokeWidth = 1.5;
    static qreal nodeExtent(bool emphasized);
    static void paintNode(QPainter &painter, QPointF center, const QColor &color, bool emphasized);

    void applyTheme(const ThemeManager &theme);

    struct Colors {
        QColor node;
        QColor curve;
    };

    [[nodiscard]] Colors colors(PitchDisplayMode mode) const;

    QColor selected;
    QColor preview;
    QColor interactionPreview;
    QColor selectionFill;
    QColor selectionBorder;

private:
    QColor m_normal;
};
