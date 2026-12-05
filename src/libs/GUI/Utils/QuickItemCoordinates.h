#pragma once

#include <QPointF>

class QQuickItem;
class QWindow;

QWindow *quickItemWindow(const QQuickItem *item);
bool quickItemWindowVisible(const QQuickItem *item);
QPointF quickItemWindowOrigin(const QQuickItem &item);
