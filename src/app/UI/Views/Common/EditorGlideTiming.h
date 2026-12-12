#ifndef EDITORGLIDETIMING_H
#define EDITORGLIDETIMING_H

#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <QScreen>
#include <QWindow>

#include <algorithm>
#include <cmath>

// Frame interval for the finger-free glide timers.
//
// A glide driven by a fixed 16 ms timer runs at roughly 62 frames per second on
// a 144 Hz display, while the rest of the window moves at the display rate and
// the difference reads as judder. Following the screen keeps the two together.
// The motion itself is integrated from the measured elapsed time, so a frame
// that arrives late still moves the viewport by the right amount.
//
// The lower bound keeps a very high refresh display from turning the glide into
// a busy loop, and `fallbackMs` keeps a screen that reports no rate on the
// interval the callers were written against.
inline int editorGlideIntervalMs(const QQuickItem *surface, const int fallbackMs) {
    const auto *window = quickItemWindow(surface);
    const QScreen *screen = window ? window->screen() : nullptr;
    const qreal refreshRate = screen ? screen->refreshRate() : 0.0;
    if (refreshRate <= 0.0)
        return fallbackMs;
    const auto interval = int(std::lround(1000.0 / refreshRate));
    return std::clamp(interval, 6, fallbackMs);
}

#endif // EDITORGLIDETIMING_H
