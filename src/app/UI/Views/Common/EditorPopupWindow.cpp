#include "EditorPopupWindow.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Quick/PopupWindowStyle.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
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
    // Qt forwards key presses to the popup but tests shortcuts against the native focus window.
    if (object == transientParent() && event->type() == QEvent::ShortcutOverride && isVisible()) {
        event->accept();
        return true;
    }
    return false;
}
