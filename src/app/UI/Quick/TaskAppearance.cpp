#include "TaskAppearance.h"
#include "ControlStyle.h"

#include <QEvent>
#include <QGuiApplication>
#include <lite/Tasking/TaskGlobal.h>
#include <qqml.h>

static void registerTaskStatus() {
    qmlRegisterUncreatableMetaObject(TaskGlobal::staticMetaObject, "DsEditor.Controls", 1, 0,
                                     "TaskStatus", "Task status values");
}
Q_COREAPP_STARTUP_FUNCTION(registerTaskStatus)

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
