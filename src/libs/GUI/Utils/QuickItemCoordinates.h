#pragma once

#include <QPointF>

class QQuickItem;

// Offscreen Quick scenes can render into a separate presentation window.
QPointF quickRenderWindowOffset(const QQuickItem &item);
QPointF quickItemWindowOrigin(const QQuickItem &item);
