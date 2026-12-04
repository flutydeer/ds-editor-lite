#include "PlatformDialogButtonBox.h"

#include <QLayout>
#include <QEvent>
#include <QPointer>
#include <QPushButton>

PlatformDialogButtonBox::PlatformDialogButtonBox(QWidget *parent)
    : PlatformDialogButtonBox(platformLayout(), parent) {
}

PlatformDialogButtonBox::PlatformDialogButtonBox(const ButtonLayout buttonLayout, QWidget *parent)
    : QDialogButtonBox(parent) {
    // Scope the override to this widget. Application/theme stylesheets still
    // control the existing Button and AccentButton instances added by callers.
    // A frameless dialog may already have polished its ancestors while creating
    // the native window. Polish this new box before installing its stylesheet
    // so Qt refreshes the cached role layout on the first display too.
    ensurePolished();
    setStyleSheet(QStringLiteral("QDialogButtonBox { button-layout: %1; }")
                      .arg(static_cast<int>(buttonLayout)));
    setCenterButtons(false);
    layout()->setContentsMargins(0, 0, 0, 0);
    layout()->setSpacing(12);
}

QDialogButtonBox::ButtonLayout PlatformDialogButtonBox::platformLayout() {
#ifdef Q_OS_MAC
    return MacLayout;
#elif defined(Q_OS_LINUX)
    // Use GNOME's cancel-before-affirmative convention rather than inheriting
    // the Windows drawing style installed by AppEnvironment.
    return GnomeLayout;
#else
    return WinLayout;
#endif
}

void PlatformDialogButtonBox::changeEvent(QEvent *event) {
    if (event->type() != QEvent::StyleChange || !isVisible()) {
        QDialogButtonBox::changeEvent(event);
        return;
    }

    // Relayout hides every button. On Cocoa this moves focus and can make
    // Return activate a different command after a theme change.
    QPointer<QPushButton> command;
    for (auto *entry : buttons()) {
        if (auto *button = qobject_cast<QPushButton *>(entry); button && button->isDefault()) {
            command = button;
            break;
        }
    }
    QPointer<QWidget> focus = window()->focusWidget();
    if (!focus || !isAncestorOf(focus))
        focus.clear();
    QDialogButtonBox::changeEvent(event);
    if (focus && focus != window()->focusWidget() && focus->isVisible() && focus->isEnabled())
        focus->setFocus(Qt::OtherFocusReason);
    if (command && !command->isDefault())
        command->setDefault(true);
}
