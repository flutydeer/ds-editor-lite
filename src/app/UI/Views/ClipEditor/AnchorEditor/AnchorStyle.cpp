#include "AnchorStyle.h"
#include "UI/Views/ClipEditor/PianoRoll/PitchDisplayStrategy.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
#include <QPainter>
#include <QPalette>
#include <algorithm>

namespace {
    constexpr qreal nodeRadius = 2.0;
    constexpr qreal ringRadius = 6.0;

    QColor withAlpha(QColor color, int alpha) {
        color.setAlpha(alpha);
        return color;
    }
}

qreal AnchorStyle::nodeExtent(bool emphasized) {
    return emphasized ? ringRadius + strokeWidth / 2 : nodeRadius;
}

void AnchorStyle::paintNode(QPainter &painter, QPointF center, const QColor &color,
                            bool emphasized) {
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(center, nodeRadius, nodeRadius);
    if (emphasized) {
        painter.setPen(QPen(color, strokeWidth));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(center, ringRadius, ringRadius);
    }
}

void AnchorStyle::applyTheme(const ThemeManager &theme) {
    const auto palette = QGuiApplication::palette();
    m_normal = theme.semanticColor(ThemeToken::CurveAnchor, palette.windowText().color());
    selected = theme.semanticColor(ThemeToken::CurveAnchorSelected, palette.highlight().color());
    preview = withAlpha(selected, PitchDisplayStrategy::anchorPreviewAlpha());
    interactionPreview = withAlpha(selected, PitchDisplayStrategy::anchorInteractionPreviewAlpha());
    selectionFill = withAlpha(selected, PitchDisplayStrategy::anchorSelectionFillAlpha());
    selectionBorder = withAlpha(selected, PitchDisplayStrategy::anchorSelectionBorderAlpha());
}

AnchorStyle::Colors AnchorStyle::colors(PitchDisplayMode mode) const {
    const auto opacity = PitchDisplayStrategy::anchorOpacity(mode);
    return {withAlpha(m_normal, std::min(m_normal.alpha(), opacity.nodeMaximumAlpha)),
            withAlpha(m_normal, std::min(m_normal.alpha(), opacity.curveMaximumAlpha))};
}
