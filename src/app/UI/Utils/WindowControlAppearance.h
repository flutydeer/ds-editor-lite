#pragma once

#include "UI/Views/MainTitleBar/TitleBarSections.h"
#include <QColor>
#include <QVariantMap>

class QFont;
class QPalette;
class QQuickItem;

QVariantMap dialogControlColors();
QFont dialogHeadingFont();
QSize dialogLabelSize(const QString &text, const QFont &font, int width = -1);
QVariant dialogLabelDescription(const QString &text, const QFont &font, const QColor &ink);
QColor updateDialogTitleAppearance(QQuickItem &shell, const QFont &font, qreal animationScale,
                                  qreal dpr);
void setSegmentedTabColors(QQuickItem &tabs, const QPalette &palette, bool popup);

QString updateWindowControlAppearance(QQuickItem &control, WindowControl role,
                                      const QColor &surface, qreal dpr);
