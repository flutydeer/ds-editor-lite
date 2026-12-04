#include "SystemWindowButton.h"
#include "TitleBarQuickView.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconSource.h"

#include <lite/GUI/Utils/IconUtils.h>
#include <lite/Support/SystemUtils.h>
#include <QDialog>
#include <QEvent>
#include <QQuickItem>
#include <QSysInfo>

SystemWindowButton::SystemWindowButton(Role role, QWidget *parent)
    : QQuickWidget(&sharedEditorQmlEngine(), parent), m_role(role) {
    setObjectName(role == Role::Minimize   ? QStringLiteral("MinimizeButton")
                  : role == Role::Maximize ? QStringLiteral("MaximizeButton")
                                           : QStringLiteral("CloseButton"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setResizeMode(SizeRootObjectToView);
    registerScreenControls();
    setSource(QUrl(QStringLiteral("qrc:/ui/SystemWindowButton.qml")));
    auto *control = rootObject();
    if (!control)
        qFatal("The window button could not be loaded");
    control->setProperty("checkable", role == Role::Maximize);
    control->setProperty("closeControl", role == Role::Close);
    TitleBarQuickView::addWidgetBackground(*this, *control);
    connect(control, &QQuickItem::windowChanged, this, [control](QQuickWindow *window) {
        if (window)
            control->setProperty("systemHovered", false);
    });
    // Native window state changes can tear down the surface currently delivering the release.
    connect(control, SIGNAL(activated(bool)), this, SIGNAL(clicked(bool)), Qt::QueuedConnection);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &SystemWindowButton::refreshAppearance);
    refreshAppearance();
    initializeAnimation();
}

void SystemWindowButton::setChecked(bool checked) {
    if (auto *control = rootObject()) {
        control->setProperty("checked", checked);
        refreshAppearance();
    }
}

bool SystemWindowButton::event(QEvent *event) {
    const bool result = QQuickWidget::event(event);
    switch (event->type()) {
        case QEvent::Enter:
        case QEvent::Leave:
            if (rootObject() && rootObject()->window() == quickWindow())
                rootObject()->setProperty("systemHovered", event->type() == QEvent::Enter);
            break;
        case QEvent::EnabledChange:
        case QEvent::FontChange:
        case QEvent::PaletteChange:
        case QEvent::DevicePixelRatioChange:
        case QEvent::LanguageChange:
            if (rootObject())
                refreshAppearance();
            break;
        default:
            break;
    }
    return result;
}

void SystemWindowButton::refreshAppearance() {
    auto *control = rootObject();
    const auto *theme = ThemeManager::instance();
    const auto color = [theme](const char *key) {
        return theme->semanticColor(QString::fromLatin1(key));
    };
    const bool closeButton = m_role == Role::Close;
    QString name, artwork;
    QChar glyph;
    switch (m_role) {
        case Role::Minimize:
            name = tr("Minimize");
            artwork = QStringLiteral("minimize");
            glyph = u'\ue921';
            break;
        case Role::Maximize: {
            const bool restored = control->property("checked").toBool();
            name = restored ? tr("Restore") : tr("Maximize");
            artwork = restored ? QStringLiteral("restore") : QStringLiteral("maximize");
            glyph = restored ? u'\ue923' : u'\ue922';
            break;
        }
        case Role::Close:
            name = tr("Close");
            artwork = QStringLiteral("close");
            glyph = u'\ue8bb';
            break;
    }
    setAccessibleName(name);
    control->setProperty("label", name);
    control->setProperty(
        "glyphSurface",
        qobject_cast<QDialog *>(window()) ? color("surface.window") : QColor(Qt::transparent));
    control->setProperty("ink", color("control.foreground.default"));
    control->setProperty("pressedInk", color("control.foreground.pressed"));
    control->setProperty("disabledInk", color("control.foreground.disabled"));
    control->setProperty("closeInk", color("window.closeButton.foreground"));
    control->setProperty("hoverFill",
                         color(closeButton ? "window.closeButton.hover" : "control.fill.hover"));
    control->setProperty(
        "pressedFill", color(closeButton ? "window.closeButton.pressed" : "control.fill.pressed"));
    if (SystemUtils::isWindows()) {
        QFont symbol(QSysInfo::productVersion() == QStringLiteral("11")
                         ? QStringLiteral("Segoe Fluent Icons")
                         : QStringLiteral("Segoe MDL2 Assets"));
        symbol.setPointSizeF(7.2);
        control->setProperty("font", symbol);
        control->setProperty("symbol", QString(glyph));
    } else {
        const auto path = QStringLiteral(":/svg/title-bar/%1_16_filled_white.svg").arg(artwork);
        const QSize size(14, 14);
        const auto image = IconUtils::createTintedSvgIcon(path, size, color("icon.primary"),
                                                          color("icon.disabled"));
        control->setProperty("artwork",
                             quickIconSource(image, size, devicePixelRatioF(),
                                             isEnabled() ? QIcon::Normal : QIcon::Disabled));
    }
}

void SystemWindowButton::updateAnimationDurations() {
    rootObject()->setProperty("enterDuration", getEffectiveAnimationTime(100));
    rootObject()->setProperty("leaveDuration", getEffectiveAnimationTime(300));
}

void SystemWindowButton::afterSetAnimationEnabled(bool) {
    updateAnimationDurations();
}

void SystemWindowButton::afterSetTimeScale(double) {
    updateAnimationDurations();
}
