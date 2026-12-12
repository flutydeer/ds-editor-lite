#include "TaskAppearance.h"
#include "ScreenControlRaster.h"

#include <QEvent>
#include <QGuiApplication>

TaskAppearance::TaskAppearance(QObject &surface) : QObject(&surface) {
    registerScreenControls();
    surface.installEventFilter(this);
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
