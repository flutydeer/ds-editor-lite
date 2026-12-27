#pragma once

#include <lite/History/HistoryFocus.h>
#include <QRectF>

#include <functional>

class EditorViewportController;

namespace EditorFocus {
    HistoryFocusVisibility visibility(const EditorViewportController &viewport,
                                      FocusRevealMode mode, const QList<QRectF> &targets);
    bool reveal(EditorViewportController &viewport, FocusRevealMode mode, bool animated,
                const std::function<QList<QRectF>()> &sceneRects);
}
