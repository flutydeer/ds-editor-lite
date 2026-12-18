#pragma once

class QQuickWindow;

namespace QuickGraphicsSharing {
    // Lets a popup or dialog reuse the graphics device of an already rendered window.
    // Must be called before the target window's scene graph is initialized.
    void adopt(QQuickWindow &window, QQuickWindow *donor = nullptr);
}
