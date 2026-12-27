#include "EditorFocus.h"
#include "EditorViewportController.h"

#include <algorithm>
#include <limits>

namespace {
    constexpr double margin = 24.0;

    QRectF targetRect(const QRectF &view, const QList<QRectF> &targets, FocusRevealMode mode) {
        QRectF result;
        auto nearest = std::numeric_limits<double>::infinity();
        for (const auto &rect : targets) {
            if (!rect.isValid())
                continue;
            if (mode == FocusRevealMode::FitAll) {
                result = result.united(rect);
                continue;
            }
            // A gap inside the selection's bounding box is not a visible object.
            if (view.intersects(rect))
                return rect;
            const auto dx = std::max({0.0, view.left() - rect.right(), rect.left() - view.right()});
            const auto dy = std::max({0.0, view.top() - rect.bottom(), rect.top() - view.bottom()});
            const auto distance = dx * dx + dy * dy;
            if (distance < nearest) {
                nearest = distance;
                result = rect;
            }
        }
        return result;
    }

    double revealOffset(double start, double size, double nearEdge, double farEdge) {
        // Bring an offscreen edge at least a fifth of the way in, at most to the center.
        const auto inset = std::clamp(margin, size * 0.2, size * 0.5);
        if (farEdge <= start)
            return farEdge - inset;
        if (nearEdge >= start + size)
            return nearEdge - size + inset;
        return start;
    }
}

HistoryFocusVisibility EditorFocus::visibility(const EditorViewportController &viewport,
                                               FocusRevealMode mode, const QList<QRectF> &targets) {
    const auto view = viewport.logicalVisibleSceneRect();
    const auto rect = targetRect(view, targets, mode);
    if (!rect.isValid())
        return HistoryFocusVisibility::ContextSwitchRequired;
    const bool visible = mode == FocusRevealMode::FitAll ? view.contains(rect)
                                                         : view.intersects(rect);
    return visible ? HistoryFocusVisibility::Visible : HistoryFocusVisibility::ScrollRequired;
}

bool EditorFocus::reveal(EditorViewportController &viewport, FocusRevealMode mode, bool animated,
                         const std::function<QList<QRectF>()> &sceneRects) {
    const auto view = viewport.logicalVisibleSceneRect();
    auto rect = targetRect(view, sceneRects(), mode);
    if (!view.isValid() || !rect.isValid())
        return false;
    if (mode == FocusRevealMode::Nearest) {
        const QPointF offset(revealOffset(view.left(), view.width(), rect.left(), rect.right()),
                             revealOffset(view.top(), view.height(), rect.top(), rect.bottom()));
        return viewport.setOffset(offset, animated) &&
               viewport.logicalVisibleSceneRect().intersects(rect);
    }

    const auto width = std::max(1.0, view.width() - 2 * margin);
    const auto height = std::max(1.0, view.height() - 2 * margin);
    if (rect.width() > width || rect.height() > height) {
        const auto x = viewport.horizontalScale() * std::min(1.0, width / rect.width());
        const auto y = viewport.verticalScale() * std::min(1.0, height / rect.height());
        if (!viewport.setScale(x, y, view.center() - view.topLeft()))
            return false;
        rect = targetRect(viewport.logicalVisibleSceneRect(), sceneRects(), mode);
    }
    return viewport.ensureVisible(rect, margin, margin, animated) &&
           viewport.logicalVisibleSceneRect().contains(rect);
}
