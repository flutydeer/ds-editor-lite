#include "EditorContextMenuPresenter.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Utils/ApplicationMenuSpec.h"
#include "UI/Utils/PopupFocus.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QGuiApplication>
#include <QEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>

namespace {
    QQmlEngine &engineFor(QQuickItem &anchor) {
        for (auto *item = &anchor; item; item = item->parentItem()) {
            if (auto *engine = qmlEngine(item))
                return *engine;
        }
        return sharedEditorQmlEngine();
    }
}

struct EditorContextMenuPresenter::Session {
    std::unique_ptr<QuickMenu> menu;
    QPointer<QQuickWindow> scene;
    QPointer<QQuickItem> previousFocus;
    QPointer<QAction> triggered;
    bool finishing = false;
};

void EditorContextMenuPresenter::popup(std::unique_ptr<QuickMenu> menu, QQuickItem *anchor,
                                       QPointF globalPosition) {
    if (!menu || menu->isEmpty() || !anchor || !quickItemWindowVisible(anchor))
        return;
    auto *presenter = anchor->findChild<EditorContextMenuPresenter *>(Qt::FindDirectChildrenOnly);
    if (!presenter)
        presenter = new EditorContextMenuPresenter(*anchor);
    presenter->open(std::move(menu), globalPosition);
}

EditorContextMenuPresenter::EditorContextMenuPresenter(QQuickItem &anchor)
    : QObject(&anchor), m_context(SingletonRegistry::current()), m_anchor(&anchor) {
    connect(&anchor, &QQuickItem::windowChanged, this, &EditorContextMenuPresenter::close);
    connect(&anchor, &QQuickItem::visibleChanged, this, [this] {
        if (!m_anchor || !m_anchor->isVisible())
            close();
    });
}

EditorContextMenuPresenter::~EditorContextMenuPresenter() {
    delete m_root.data();
}

void EditorContextMenuPresenter::open(std::unique_ptr<QuickMenu> menu, QPointF globalPosition) {
    close();
    if (m_scene != m_anchor->window()) {
        delete m_root.data();
        m_scene = m_anchor->window();
    }
    if (!m_root && !createRoot())
        return;
    m_session = std::make_shared<Session>();
    m_session->scene = m_scene;
    m_session->previousFocus = m_scene->activeFocusItem();
    m_session->menu = std::move(menu);
    emit openRequested(m_session->menu.get(), m_anchor->mapFromGlobal(globalPosition));
}

bool EditorContextMenuPresenter::createRoot() {
    auto &engine = engineFor(*m_anchor);
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/EditorContextMenu.qml")));
    auto *object = component.createWithInitialProperties({{"presenter", QVariant::fromValue(this)}});
    m_root = qobject_cast<QQuickItem *>(object);
    if (!m_root) {
        qWarning().noquote() << component.errorString();
        delete object;
        return false;
    }
    m_root->setParent(this);
    m_root->setParentItem(m_anchor);
    return true;
}

ApplicationMenuSpec EditorContextMenuPresenter::prepare(QObject *source) {
    const SingletonRegistry::Scope scope(m_context);
    if (auto *menu = qobject_cast<QuickMenu *>(source)) {
        emit menu->aboutToShow();
        const auto ratio = m_scene ? m_scene->effectiveDevicePixelRatio() : 1.0;
        return applicationMenuSpec(*menu, ratio, QGuiApplication::font());
    }
    return {};
}

void EditorContextMenuPresenter::presented(QObject *source, QQuickItem *content) {
    const SingletonRegistry::Scope scope(m_context);
    if (!content)
        return;
    content->setObjectName(QStringLiteral("editorContextMenuContent"));
    if (auto *window = content->window(); window && window->type() == Qt::Popup) {
        ObjectContext::bind(window);
        if (m_session && source == m_session->menu.get())
            window->installEventFilter(this);
    }
}

void EditorContextMenuPresenter::dismissed(QObject *source, QQuickItem *) {
    const SingletonRegistry::Scope scope(m_context);
    if (auto *menu = qobject_cast<QuickMenu *>(source))
        emit menu->aboutToHide();
    if (m_session && source == m_session->menu.get())
        finish();
}

void EditorContextMenuPresenter::currentActionChanged(QObject *source, QObject *object) {
    const SingletonRegistry::Scope scope(m_context);
    auto *action = qobject_cast<QAction *>(object);
    if (auto *menu = qobject_cast<QuickMenu *>(source); menu && (!action || !action->isEnabled()))
        emit menu->hovered(action);
    if (action && action->isEnabled())
        action->hover();
}

void EditorContextMenuPresenter::trigger(QObject *action) {
    if (m_session)
        m_session->triggered = qobject_cast<QAction *>(action);
}

bool EditorContextMenuPresenter::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Leave && m_session && !m_session->finishing)
        currentActionChanged(m_session->menu.get(), nullptr);
    return QObject::eventFilter(watched, event);
}

void EditorContextMenuPresenter::close() {
    if (!m_session || m_session->finishing)
        return;
    emit closeRequested();
    finish();
}

void EditorContextMenuPresenter::finish() {
    if (!m_session || m_session->finishing)
        return;
    m_session->finishing = true;
    // A new request can reuse the window before a dismissed menu's command runs.
    QMetaObject::invokeMethod(this, [this, session = m_session] {
        const SingletonRegistry::Scope scope(m_context);
        const QPointer<EditorContextMenuPresenter> alive(this);
        const bool restore = m_session == session;
        if (restore)
            m_session.reset();
        if (!m_anchor || m_anchor->window() != session->scene || !quickItemWindowVisible(m_anchor))
            return;
        if (restore) {
            auto *target = session->previousFocus.data();
            PopupFocus::restore(session->scene,
                                target && target->window() == session->scene ? target : nullptr);
        }
        const auto &action = session->triggered;
        if (alive && action && action->isEnabled() && action->isVisible())
            action->trigger();
    }, Qt::QueuedConnection);
}
