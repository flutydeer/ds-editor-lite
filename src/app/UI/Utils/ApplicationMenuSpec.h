#pragma once

#include <QVariantMap>

class Menu;
class QFont;
class QuickMenu;

QVariantMap applicationMenuSpec(Menu &menu);
QVariantMap applicationMenuSpec(QuickMenu &menu, qreal dpr, const QFont &font);
