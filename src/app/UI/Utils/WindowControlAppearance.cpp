#include "WindowControlAppearance.h"
#include "UI/Utils/QuickIconSource.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/Support/SystemUtils.h>
#include <QCoreApplication>
#include <QQuickItem>
#include <QSysInfo>

QString updateWindowControlAppearance(QQuickItem &control, WindowControl role,
                                      const QColor &surface, qreal dpr) {
    const auto *theme = ThemeManager::instance();
    const auto color = [theme](const char *key) {
        return theme->semanticColor(QString::fromLatin1(key));
    };
    QString name;
    QString artwork;
    QChar glyph;
    switch (role) {
        case WindowControl::Minimize:
            name = QCoreApplication::translate("SystemWindowButton", "Minimize");
            artwork = QStringLiteral("minimize");
            glyph = u'\ue921';
            break;
        case WindowControl::Maximize: {
            const bool restored = control.property("checked").toBool();
            name = restored ? QCoreApplication::translate("SystemWindowButton", "Restore")
                            : QCoreApplication::translate("SystemWindowButton", "Maximize");
            artwork = restored ? QStringLiteral("restore") : QStringLiteral("maximize");
            glyph = restored ? u'\ue923' : u'\ue922';
            break;
        }
        case WindowControl::Close:
            name = QCoreApplication::translate("SystemWindowButton", "Close");
            artwork = QStringLiteral("close");
            glyph = u'\ue8bb';
            break;
    }
    const bool close = role == WindowControl::Close;
    control.setProperty("label", name);
    control.setProperty("glyphSurface", surface);
    control.setProperty("ink", color("control.foreground.default"));
    control.setProperty("pressedInk", color("control.foreground.pressed"));
    control.setProperty("disabledInk", color("control.foreground.disabled"));
    control.setProperty("closeInk", color("window.closeButton.foreground"));
    control.setProperty("hoverFill",
                        color(close ? "window.closeButton.hover" : "control.fill.hover"));
    control.setProperty("pressedFill",
                        color(close ? "window.closeButton.pressed" : "control.fill.pressed"));
    if (SystemUtils::isWindows()) {
        QFont symbol(QSysInfo::productVersion() == QStringLiteral("11")
                         ? QStringLiteral("Segoe Fluent Icons")
                         : QStringLiteral("Segoe MDL2 Assets"));
        symbol.setPointSizeF(7.2);
        control.setProperty("font", symbol);
        control.setProperty("symbol", QString(glyph));
    } else {
        const QSize size(14, 14);
        const auto path = QStringLiteral(":/svg/title-bar/%1_16_filled_white.svg").arg(artwork);
        const auto icon = IconUtils::createTintedSvgIcon(path, size, color("icon.primary"),
                                                         color("icon.disabled"));
        control.setProperty("artwork", quickIconSource(icon, size, dpr,
                              control.isEnabled() ? QIcon::Normal : QIcon::Disabled));
    }
    return name;
}
