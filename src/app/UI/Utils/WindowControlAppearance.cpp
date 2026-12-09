#include "WindowControlAppearance.h"
#include "UI/Utils/QuickIconSource.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/Support/SystemUtils.h>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QFont>
#include <QFontMetrics>
#include <QPalette>
#include <QTextDocument>
#include <QQuickItem>
#include <QSysInfo>

QVariantMap dialogControlColors() {
    QVariantMap result;
    const auto *theme = ThemeManager::instance();
    for (const auto key : {"control.fill.default", "control.fill.hover", "control.fill.pressed",
                           "control.fill.disabled", "control.fill.checked", "control.fill.checkedHover",
                           "control.fill.checkedPressed", "control.fill.checkedDisabled",
                           "control.foreground.default", "control.foreground.disabled",
                           "control.foreground.pressed",
                           "control.border.default", "control.border.disabled", "control.border.focus",
                           "checkBox.fill.unchecked", "checkBox.fill.uncheckedHover",
                           "checkBox.fill.uncheckedPressed", "border.default", "border.subtle",
                           "border.strong", "selection.fill", "selection.hoverFill",
                           "selection.inactiveFill", "selection.textFill", "selection.text",
                           "surface.input", "surface.popup", "surface.raised", "surface.window",
                           "surface.panel", "text.primary", "text.secondary", "text.accent",
                           "accent.subtle", "tooltip.text", "tooltip.background", "tooltip.border",
                           "scrollbar.handle", "scrollbar.handleHover", "scrollbar.handlePressed",
                           "accent.default", "accent.hover",
                           "accent.pressed", "text.onAccent", "overlay.scrim",
                           "control.foreground.checkedPressed", "control.foreground.checkedDisabled"})
        result.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
    return result;
}

QSize dialogLabelSize(const QString &text, const QFont &font, int width) {
    if (text.isEmpty())
        return {0, 0};
    if (Qt::mightBeRichText(text)) {
        QTextDocument document;
        document.setDocumentMargin(0);
        document.setDefaultFont(font);
        document.setHtml(text);
        if (width < 0)
            document.adjustSize();
        else
            document.setTextWidth(width);
        return {qCeil(document.idealWidth()), qCeil(document.size().height())};
    }
    const QFontMetrics metrics(font);
    const auto wrapped = [&](int lineWidth) {
        return metrics.boundingRect(QRect(0, 0, lineWidth, 2000), Qt::TextWordWrap, text).size();
    };
    if (width >= 0)
        return wrapped(width);
    // Balance short paragraphs at the same font-relative measures as Qt's word-wrapped labels.
    const int measure = qMax(1, metrics.averageCharWidth()) * 80;
    auto size = wrapped(measure);
    if (size.height() < 4 * metrics.lineSpacing() && size.width() > measure / 2)
        size = wrapped(measure / 2);
    if (size.height() < 2 * metrics.lineSpacing() && size.width() > measure / 4)
        size = wrapped(measure / 4);
    return size;
}

QFont dialogHeadingFont() {
    auto font = QGuiApplication::font();
    font.setPointSize(13);
    return font;
}

QVariant dialogLabelDescription(const QString &text, const QFont &font, const QColor &ink) {
    if (text.isEmpty())
        return QVariant::fromValue(nullptr);
    return QVariantMap{{"text", text}, {"font", font}, {"rich", Qt::mightBeRichText(text)},
                       {"ink", ink}, {"alignment", int(text.isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft)}};
}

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

QColor updateDialogTitleAppearance(QQuickItem &shell, const QFont &font, qreal animationScale,
                                  qreal dpr) {
    const auto *theme = ThemeManager::instance();
    const auto surface = theme->semanticColor(QStringLiteral("surface.window"));
    shell.setProperty("surface", surface);
    shell.setProperty("captionFont", font);
    shell.setProperty("captionInk", theme->semanticColor(QStringLiteral("text.emphasis")));
    shell.setProperty("divider", theme->semanticColor(QStringLiteral("border.subtle")));
    shell.setProperty("animationScale", animationScale);
    if (!shell.property("nativeFrame").toBool() && !shell.property("trafficLights").toBool()) {
        auto *button = shell.property("closeButton").value<QQuickItem *>();
        updateWindowControlAppearance(*button, WindowControl::Close, surface, dpr);
    }
    return surface;
}

void setSegmentedTabColors(QQuickItem &tabs, const QPalette &palette, bool popup) {
    const auto color = [&](const QString &token, QPalette::ColorRole fallback) {
        const auto *theme = ThemeManager::instance();
        const auto resolved = theme ? theme->semanticColor(token) : QColor{};
        return resolved.isValid() ? resolved : palette.color(fallback);
    };
    tabs.setProperty("restFill", color(QStringLiteral("accent.subtle"), QPalette::Button));
    tabs.setProperty("hoverFill", color(QStringLiteral("control.fill.hover"), QPalette::Midlight));
    tabs.setProperty("checkedFill", color(QStringLiteral("selection.fill"), QPalette::Highlight));
    tabs.setProperty("ink", color(QStringLiteral("text.primary"), QPalette::ButtonText));
    tabs.setProperty("checkedInk", color(QStringLiteral("text.accent"), QPalette::HighlightedText));
    const auto surface = popup ? QStringLiteral("surface.popup") : QStringLiteral("surface.panel");
    tabs.setProperty("underlyingColor", color(surface, QPalette::Window));
}
