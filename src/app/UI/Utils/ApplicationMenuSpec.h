#pragma once

#include <QVariantMap>

class QFont;
class QuickMenu;

QVariantMap applicationMenuSpec(QuickMenu &menu, qreal dpr, const QFont &font);
