#include "ControlStyle.h"
#include "DialogFocus.h"
#include "FocusTapObserver.h"
#include "PixelAlignment.h"
#include "TextContextTarget.h"
#include "UI/Utils/QuickIconSource.h"
#include <lite/GUI/Utils/IconUtils.h>
#include <QSysInfo>
#include <lite/GUI/Controls/LevelMeterItem.h>

#include <QApplication>
#include <QEvent>
#include <QStyle>
#include <qqml.h>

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

bool ControlStyle::showMnemonics() const {
    return QApplication::style()->styleHint(QStyle::SH_UnderlineShortcut);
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
