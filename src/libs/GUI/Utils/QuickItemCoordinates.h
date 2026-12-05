#pragma once

#include <QPointF>

class QQuickItem;
class QWindow;

// Offscreen Quick scenes can render into a separate presentation window.
QWindow *quickRenderWindow(const QQuickItem *item);
bool quickItemWindowVisible(const QQuickItem *item);
QPointF quickRenderWindowOffset(const QQuickItem &item);
QPointF quickItemWindowOrigin(const QQuickItem &item);
