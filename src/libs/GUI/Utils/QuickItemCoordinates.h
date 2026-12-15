#pragma once

class QQuickItem;
class QWindow;

QWindow *quickItemWindow(const QQuickItem *item);
bool quickItemWindowVisible(const QQuickItem *item);
