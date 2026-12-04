#include "SystemWindowButton.h"
#include "DialogTitleItem.h"
#include "UI/Utils/WindowControlAppearance.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QDialog>
#include <QEvent>
#include <QQuickItem>

SystemWindowButton::SystemWindowButton(QWidget *parent)
    : QQuickWidget(&sharedEditorQmlEngine(), parent) {
    setObjectName(QStringLiteral("CloseButton"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setResizeMode(SizeRootObjectToView);
    registerScreenControls();
    setSource(QUrl(QStringLiteral("qrc:/ui/SystemWindowButton.qml")));
    auto *control = rootObject();
    if (!control)
        qFatal("The window button could not be loaded");
    control->setProperty("closeControl", true);
    DialogTitleItem::addWidgetBackground(*this, *control);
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
    setAccessibleName(updateWindowControlAppearance(*control, WindowControl::Close, surface,
                                                     devicePixelRatioF()));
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
