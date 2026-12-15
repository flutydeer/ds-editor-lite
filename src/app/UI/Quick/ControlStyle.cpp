#include "ControlStyle.h"
#include "DialogFocus.h"
#include "FocusTapObserver.h"
#include "PixelAlignment.h"
#include "TextContextTarget.h"
#include "UI/Utils/QuickIconSource.h"
#include <lite/GUI/Utils/IconUtils.h>
#include <QSysInfo>
#include <lite/GUI/Controls/LevelMeterItem.h>

#include <QGuiApplication>
#include <QFontMetricsF>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>
#include <QEvent>
#include <lite/GUI/Theme/ThemeManager.h>
#include <qqml.h>
#ifdef Q_OS_WIN
#  include <qt_windows.h>
#endif

void registerScreenControls() {
    static constexpr char uri[] = "DsEditor.Controls";
    [[maybe_unused]] static const int types[] = {
        qmlRegisterType<ScreenRoot>(uri, 1, 0, "ScreenRoot"),
        qmlRegisterType<PixelAlignedFrame>(uri, 1, 0, "PixelAlignedFrame"),
        qmlRegisterType<PixelAlignedRect>(uri, 1, 0, "PixelAlignedRect"),
        qmlRegisterType<LevelMeterItem>(uri, 1, 0, "LevelMeterItem"),
        qmlRegisterType<ContextMenuTarget>(uri, 1, 0, "ContextMenuTarget"),
        qmlRegisterType<TextContextTarget>(uri, 1, 0, "TextContextTarget"),
        qmlRegisterUncreatableType<DialogFocus>(uri, 1, 0, "DialogFocus",
                                               QStringLiteral("Attached properties only")),
        qmlRegisterType<FocusTapObserver>(uri, 1, 0, "FocusTapObserver"),
        qmlRegisterSingletonType<ControlStyle>(
            uri, 1, 0, "ControlStyle",
            [](QQmlEngine *, QJSEngine *) { return new ControlStyle; }),
    };
}
Q_COREAPP_STARTUP_FUNCTION(registerScreenControls)

ControlStyle::ControlStyle(QObject *parent) : QObject(parent) {
    QCoreApplication::instance()->installEventFilter(this);
}

QFont ControlStyle::controlFont() const {
    return QGuiApplication::font();
}

QFont ControlStyle::windowSymbolFont() const {
    QFont symbol(QSysInfo::productVersion() == QStringLiteral("11")
                     ? QStringLiteral("Segoe Fluent Icons")
                     : QStringLiteral("Segoe MDL2 Assets"));
    symbol.setPointSizeF(7.2);
    return symbol;
}

QString ControlStyle::windowIcon(const QString &name, const QColor &tint, qreal dpr) const {
    const QSize size(14, 14);
    const auto path = QStringLiteral(":/svg/title-bar/%1_16_filled_white.svg").arg(name);
    const auto icon = IconUtils::createTintedSvgIcon(path, size, tint, tint);
    return quickIconSource(icon, size, dpr, QIcon::Normal);
}

int ControlStyle::listItemHeight(const QFont &font, int iconSize) {
    // Desktop Windows leaves an extra pixel above and below the row contents.
    const int inset = QGuiApplication::platformName() == QStringLiteral("windows") ? 1 : 0;
    return qMax(qCeil(QFontMetricsF(font).height()), iconSize > 0 ? iconSize + 2 : 0) + 2 * inset;
}

bool ControlStyle::showMnemonics() {
#ifdef Q_OS_WIN
    BOOL alwaysShow = FALSE;
    if (QGuiApplication::platformName() == QStringLiteral("windows") &&
        SystemParametersInfoW(SPI_GETKEYBOARDCUES, 0, &alwaysShow, 0))
        return alwaysShow;
#endif
    const auto *theme = QGuiApplicationPrivate::platformTheme();
    return theme && theme->themeHint(QPlatformTheme::UnderlineShortcut).toBool();
}

int ControlStyle::messageIconSize() const {
    return dialogIconSize;
}

QUrl ControlStyle::questionIcon(qreal dpr) const {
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

QString ControlStyle::mnemonicText(const QString &text, bool underline) const {
    // Preserve escaped ampersands and keep untrusted labels out of the markup.
    QString result;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const bool marker = text.at(i) == u'&';
        if (marker && ++i == text.size())
            break;
        const auto ch = text.at(i);
        if (!underline) {
            result += ch;
            continue;
        }
        const auto escaped = QString(ch).toHtmlEscaped();
        result += marker && ch != u'&' ? QStringLiteral("<u>") + escaped + QStringLiteral("</u>")
                                       : escaped;
    }
    return result;
}

bool ControlStyle::eventFilter(QObject *watched, QEvent *event) {
    if (watched == QCoreApplication::instance() && event->type() == QEvent::ApplicationFontChange)
        emit controlFontChanged();
    return QObject::eventFilter(watched, event);
}
