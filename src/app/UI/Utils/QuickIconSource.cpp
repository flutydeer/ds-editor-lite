#include "QuickIconSource.h"

#include <lite/GUI/Utils/IconUtils.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QBuffer>
#include <QSysInfo>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>

QString quickIconSource(const QIcon &icon, QSize size, qreal dpr, QIcon::Mode mode) {
    if (icon.isNull())
        return {};
    const auto pixmap = icon.pixmap(size, dpr, mode);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!pixmap.save(&buffer, "PNG"))
        return {};
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
}

QFont QuickIcons::windowSymbolFont() const {
    QFont symbol(QSysInfo::productVersion() == QStringLiteral("11")
                     ? QStringLiteral("Segoe Fluent Icons")
                     : QStringLiteral("Segoe MDL2 Assets"));
    symbol.setPointSizeF(7.2);
    return symbol;
}

QString QuickIcons::windowIcon(const QString &name, const QColor &tint, qreal dpr) const {
    const QSize size(14, 14);
    const auto path = QStringLiteral(":/svg/title-bar/%1_16_filled_white.svg").arg(name);
    const auto icon = IconUtils::createTintedSvgIcon(path, size, tint, tint);
    return quickIconSource(icon, size, dpr, QIcon::Normal);
}

QUrl QuickIcons::questionIcon(qreal dpr) const {
    return dialogIconSource(DialogIcon::Question, dialogIconSize, dpr);
}

QUrl dialogIconSource(DialogIcon kind, int side, qreal dpr) {
    const auto render = [side, dpr](QPlatformTheme::StandardPixmap type, const QString &glyph,
                                    const QColor &color) {
        const QSize size(side, side);
        QIcon icon;
        if (auto *theme = QGuiApplicationPrivate::platformTheme()) {
            const auto pixmap = theme->standardPixmap(type, size * dpr);
            if (!pixmap.isNull())
                icon = QIcon(pixmap);
        }
        if (icon.isNull())
            icon = IconUtils::createTintedSvgIcon(
                QStringLiteral(":/svg/icons/%1_16_filled.svg").arg(glyph), size, color, color);
        return QUrl(quickIconSource(icon, size, dpr, QIcon::Normal));
    };
    const auto *theme = ThemeManager::instance();
    switch (kind) {
        case DialogIcon::Information:
            return render(QPlatformTheme::MessageBoxInformation, QStringLiteral("info"),
                          theme->semanticColor(ThemeToken::AccentDefault));
        case DialogIcon::Question:
            return render(QPlatformTheme::MessageBoxQuestion, QStringLiteral("question_circle"),
                          theme->semanticColor(ThemeToken::AccentDefault));
        case DialogIcon::Warning:
            return render(QPlatformTheme::MessageBoxWarning, QStringLiteral("warning"),
                          theme->semanticColor(ThemeToken::StatusWarning));
        case DialogIcon::Critical:
            return render(QPlatformTheme::MessageBoxCritical, QStringLiteral("dismiss_circle"),
                          theme->semanticColor(ThemeToken::StatusError));
        case DialogIcon::None:
            return {};
    }
    return {};
}
