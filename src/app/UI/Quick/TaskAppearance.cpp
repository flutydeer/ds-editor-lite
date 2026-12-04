#include "TaskAppearance.h"
#include "ScreenControlRaster.h"

#include <QEvent>
#include <QGuiApplication>

TaskAppearance::TaskAppearance(QObject &surface) : QObject(&surface) {
    registerScreenControls();
    surface.installEventFilter(this);
    refreshAppearance();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TaskAppearance::refreshAppearance);
    initializeAnimation();
}

QFont TaskAppearance::controlFont() const {
    return QGuiApplication::font();
}

bool TaskAppearance::eventFilter(QObject *watched, QEvent *event) {
    const auto type = event->type();
    if (type == QEvent::FontChange || type == QEvent::ApplicationFontChange)
        emit appearanceChanged();
    else if (type == QEvent::Show || type == QEvent::Hide) {
        m_presented = type == QEvent::Show;
        emit presentationChanged();
    }
    return QObject::eventFilter(watched, event);
}

void TaskAppearance::refreshAppearance() {
    const auto *theme = ThemeManager::instance();
    for (const auto *token :
         {"surface.window", "text.primary", "border.subtle", "control.fill.hover",
          "control.foreground.disabled", "selection.fill", "accent.default", "accent.hover",
          "status.info", "status.warning", "status.error", "scrollbar.handle",
          "scrollbar.handleHover", "scrollbar.handlePressed"}) {
        const auto key = QString::fromLatin1(token);
        m_colors.insert(key, theme->semanticColor(key));
    }
    emit appearanceChanged();
}
