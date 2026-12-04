#pragma once

#include "UI/Views/MainTitleBar/TitleBarSections.h"
#include <QColor>

class QQuickItem;

QString updateWindowControlAppearance(QQuickItem &control, WindowControl role,
                                      const QColor &surface, qreal dpr);
