#include "SystemWindowButton.h"
#include "TitleBarQuickView.h"
#include "WindowControlAppearance.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QDialog>
#include <QEvent>
#include <QQuickItem>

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
    const auto surface =
        qobject_cast<QDialog *>(window())
            ? ThemeManager::instance()->semanticColor(QStringLiteral("surface.window"))
            : QColor(Qt::transparent);
    setAccessibleName(updateWindowControlAppearance(*control, m_role, surface, devicePixelRatioF()));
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
