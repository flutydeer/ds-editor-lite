#include "EditorPopupWindow.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Quick/PopupWindowStyle.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
#include <QPointerEvent>
#include <QQuickItem>

namespace {
    void updateSurface(QQuickWindow &window) {
        PopupWindowStyle::prepareSurface(
            window, ThemeManager::instance()->semanticColor(ThemeToken::SurfacePopup));
    }
}

EditorPopupWindow::EditorPopupWindow() : QQuickView(&sharedEditorQmlEngine(), nullptr) {
    setFlags(Qt::Popup | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus);
    setResizeMode(SizeRootObjectToView);
    installEditorQuickIcons(*engine());
    updateSurface(*this);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this] { updateSurface(*this); });
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow *focus) {
        if (!isVisible() || focus == transientParent())
            return;
        for (auto *window = focus; window; window = window->transientParent()) {
            if (window == this)
                return;
        }
        close();
    });
}

void EditorPopupWindow::showEvent(QShowEvent *event) {
    QQuickView::showEvent(event);
    updateSurface(*this);
    contentItem()->forceActiveFocus(Qt::PopupFocusReason);
    qGuiApp->installEventFilter(this);
}

void EditorPopupWindow::hideEvent(QHideEvent *event) {
    qGuiApp->removeEventFilter(this);
    QQuickView::hideEvent(event);
}

bool EditorPopupWindow::eventFilter(QObject *object, QEvent *event) {
    // Some platforms activate the child popup even when it requests no focus.
    // Keep the combo focused while its own list receives keyboard input.
    if (object == this && event->type() == QEvent::FocusOut) {
        auto *focus = QGuiApplication::focusWindow();
        if (focus && focus->type() == Qt::Popup && focus->transientParent() == this)
            return true;
    }
    if (object->isWindowType() && PopupWindowStyle::consumeTouchMouse(event))
        return true;
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TouchBegin) {
        auto *receiver = qobject_cast<QWindow *>(object);
        const auto *pointer = static_cast<QPointerEvent *>(event);
        if (!receiver || !pointer->pointCount())
            return false;
        const auto position = pointer->points().constFirst().globalPosition().toPoint();
        const bool child = receiver->type() == Qt::Popup && receiver->transientParent() == this;
        const bool touch = receiver == this && event->type() == QEvent::TouchBegin;
        if ((child || touch) && !receiver->geometry().contains(position)) {
            // Close one level. Replaying the press would reopen the same combo
            // or start a workspace drag whose release goes to the parent popup.
            receiver->close();
            event->accept();
            return true;
        }
    }
    // Qt forwards key presses to the popup but tests shortcuts against the native focus window.
    if (object == transientParent() && event->type() == QEvent::ShortcutOverride && isVisible()) {
        event->accept();
        return true;
    }
    return false;
}
