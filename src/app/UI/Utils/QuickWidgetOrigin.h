#pragma once

#include <QPointF>
#include <functional>

class QQuickWidget;
class QQuickItem;

// A widget-backed Quick scene starts at zero even when its top-left corner
// lies between physical pixels in the top-level window.
void observeQuickWidgetOrigin(QQuickWidget &host, QQuickItem &item,
                              std::function<void(QPointF)> changed);
