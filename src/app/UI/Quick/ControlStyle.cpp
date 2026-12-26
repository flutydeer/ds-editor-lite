#include "ControlStyle.h"
#include "DialogFocus.h"
#include "DirectScrollInput.h"
#include "FocusTapObserver.h"
#include "PixelAlignment.h"
#include "PopupWindowStyle.h"
#include "TextContextTarget.h"
#include "UI/Utils/QuickIconSource.h"
#include <lite/GUI/Controls/LevelMeterItem.h>

#include <QGuiApplication>
#include <QFontMetricsF>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>
#include <QEvent>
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
        qmlRegisterType<DirectScrollInput>(uri, 1, 0, "DirectScrollInput"),
        qmlRegisterSingletonType<QuickIcons>(
            uri, 1, 0, "QuickIcons", [](QQmlEngine *, QJSEngine *) { return new QuickIcons; }),
        qmlRegisterSingletonType<PopupWindowStyle>(
            uri, 1, 0, "PopupWindowStyle",
            [](QQmlEngine *, QJSEngine *) { return new PopupWindowStyle; }),
        qmlRegisterSingletonType(QUrl(QStringLiteral("qrc:/ui/metrics/UiMetrics.qml")), uri, 1, 0,
                                 "UiMetrics"),
        qmlRegisterSingletonType<ControlStyle>(
            uri, 1, 0, "ControlStyle", [](QQmlEngine *, QJSEngine *) { return new ControlStyle; }),
    };
}
Q_COREAPP_STARTUP_FUNCTION(registerScreenControls)

ControlStyle::ControlStyle(QObject *parent) : QObject(parent) {
    QCoreApplication::instance()->installEventFilter(this);
}

QFont ControlStyle::controlFont() const {
    return QGuiApplication::font();
}

int ControlStyle::widestText(const QStringList &labels, const QFont &font) {
    const QFontMetricsF metrics(font);
    qreal widest = 0;
    for (const auto &label : labels)
        widest = qMax(widest, metrics.horizontalAdvance(label));
    return qCeil(widest);
}

int ControlStyle::listItemHeight(const QFont &font, int iconSize) {
    constexpr int verticalPadding = 4;
    // Desktop Windows leaves an extra pixel above and below the row contents.
    const int inset = QGuiApplication::platformName() == QStringLiteral("windows") ? 1 : 0;
    const int content = qMax(qCeil(QFontMetricsF(font).height()), iconSize > 0 ? iconSize + 2 : 0);
    return content + 2 * (verticalPadding + inset);
}

int ControlStyle::menuRowHeight(const QFont &font, int iconSize) {
    return menuRowHeight(QFontMetrics(font).height(), iconSize);
}

int ControlStyle::menuRowHeight(int textHeight, int iconSize) {
    constexpr int verticalPadding = 5;
    return qMax(iconSize, textHeight) + 2 * verticalPadding;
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

QString ControlStyle::mnemonicText(const QString &text, bool underline) {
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
