#include "EditorPopupWindow.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Quick/PopupWindowStyle.h"
#include "UI/Quick/QuickGraphicsSharing.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QPointerEvent>
#include <QQuickItem>
#include <QScreen>
#include <QTimer>
#include <QtMath>

namespace {
    Q_LOGGING_CATEGORY(lcPopupWarmup, "dseditor.quick.popup");

    void updateSurface(QQuickWindow &window) {
        PopupWindowStyle::prepareSurface(
            window, ThemeManager::instance()->semanticColor(ThemeToken::SurfacePopup));
    }
}

EditorPopupWindow::EditorPopupWindow() : QQuickView(&sharedEditorQmlEngine(), nullptr) {
    setFlags(Qt::Popup | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus);
    setResizeMode(SizeRootObjectToView);
    // Title bar and editor popups stay alive between openings. Keep their scene graph and
    // graphics resources so reopening only synchronizes and presents the existing content.
    setPersistentSceneGraph(true);
    setPersistentGraphics(true);
    installEditorQuickIcons(*engine());
    updateSurface(*this);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        updateSurface(*this);
        if (!m_warmedUp || isVisible() || m_warmingUp)
            return;
        m_warmedUp = false;
        QTimer::singleShot(0, this, [this] {
            if (isVisible()) {
                m_warmedUp = true;
                return;
            }
            warmUpOffscreen(m_warmupOwner.data());
        });
    });
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow *focus) {
        if (m_warmingUp || !isVisible() || focus == transientParent())
            return;
        for (auto *window = focus; window; window = window->transientParent()) {
            if (window == this)
                return;
        }
        hide();
    });
}

QQuickWindow *EditorPopupWindow::ownerWindow() const {
    for (auto *ancestor = parent(); ancestor; ancestor = ancestor->parent()) {
        if (auto *window = qobject_cast<QQuickWindow *>(ancestor))
            return window;
    }
    return nullptr;
}

bool EditorPopupWindow::prepareWarmUpContent() {
    return rootObject() != nullptr;
}

void EditorPopupWindow::warmUpOffscreen(QQuickWindow *owner) {
    if (m_warmedUp || m_warmingUp || isVisible())
        return;
    if (!owner)
        owner = ownerWindow();
    if (owner)
        m_warmupOwner = owner;
    if (!owner || !owner->isSceneGraphInitialized())
        return;
    if (!prepareWarmUpContent())
        return;
    const auto *root = rootObject();
    if (!root)
        return;
    const int width = qCeil(root->implicitWidth());
    const int height = qCeil(root->implicitHeight());
    if (width <= 0 || height <= 0)
        return;

    const QRect hiddenGeometry(owner->geometry().topLeft(), QSize(width, height));

    if (transientParent() != owner)
        setTransientParent(owner);
    QElapsedTimer warmupTimer;
    warmupTimer.start();
    m_warmingUp = true;
    bool rendered = false;
    QEventLoop frameLoop;
    connect(this, &QQuickWindow::frameSwapped, &frameLoop, [&] {
        rendered = true;
        frameLoop.quit();
    });
    connect(this, &QQuickWindow::sceneGraphError, &frameLoop, [&] { frameLoop.quit(); });
    setOpacity(0.0);
    setGeometry(hiddenGeometry);
    show();
    QTimer::singleShot(3000, &frameLoop, &QEventLoop::quit);
    frameLoop.exec();
    hide();
    setOpacity(1.0);
    m_warmingUp = false;
    m_warmedUp = rendered;
    qCDebug(lcPopupWarmup) << (rendered ? "warmed" : "warm-up timed out")
                           << metaObject()->className() << width << "x" << height
                           << warmupTimer.elapsed() << "ms";
}

void EditorPopupWindow::showEvent(QShowEvent *event) {
    QuickGraphicsSharing::adopt(*this, qobject_cast<QQuickWindow *>(transientParent()));
    QQuickView::showEvent(event);
    updateSurface(*this);
    if (!m_warmingUp) {
        contentItem()->forceActiveFocus(Qt::PopupFocusReason);
        qGuiApp->installEventFilter(this);
    }
}

void EditorPopupWindow::hideEvent(QHideEvent *event) {
    qGuiApp->removeEventFilter(this);
    QQuickView::hideEvent(event);
}

bool EditorPopupWindow::eventFilter(QObject *object, QEvent *event) {
    if (m_warmingUp)
        return false;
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
            if (receiver == this)
                hide();
            else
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
