#pragma once

#include "UI/Views/MainTitleBar/TitleBarSections.h"
#include <QColor>
#include <QString>

class QFont;
class QQuickItem;

QColor updateDialogTitleAppearance(QQuickItem &shell, const QFont &font, qreal animationScale,
                                  qreal dpr);

QString updateWindowControlAppearance(QQuickItem &control, WindowControl role,
                                      const QColor &surface, qreal dpr);
