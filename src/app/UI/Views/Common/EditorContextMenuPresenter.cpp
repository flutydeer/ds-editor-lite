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

void EditorContextMenuPresenter::popup(std::unique_ptr<QuickMenu> menu, QQuickItem *anchor,
                                       QPointF globalPosition) {
    if (!menu || menu->isEmpty() || !anchor || !quickItemWindowVisible(anchor))
        return;
    auto *presenter = anchor->findChild<EditorContextMenuPresenter *>(
        QString(), Qt::FindDirectChildrenOnly);
    if (!presenter)
        presenter = new EditorContextMenuPresenter(*anchor);
    const QPointer<EditorContextMenuPresenter> guard(presenter);
    if (!presenter->open(std::move(menu), globalPosition) && guard && !presenter->m_root)
        delete presenter;
}

EditorContextMenuPresenter::EditorContextMenuPresenter(QQuickItem &anchor)
    : QObject(&anchor), m_context(SingletonRegistry::current()), m_anchor(&anchor),
      m_scene(anchor.window()) {
    connect(&anchor, &QQuickItem::windowChanged, this, &EditorContextMenuPresenter::close);
    connect(&anchor, &QQuickItem::visibleChanged, this, [this] {
        if (!m_anchor || !m_anchor->isVisible())
            close();
    });
}

EditorContextMenuPresenter::~EditorContextMenuPresenter() {
    delete m_root.data();
    m_menu.reset();
}

QObject *EditorContextMenuPresenter::sourceMenu() const {
    return m_menu.get();
}

bool EditorContextMenuPresenter::ensureRoot() {
    if (m_root)
        return true;
    if (!m_anchor)
        return false;
    auto &engine = engineFor(*m_anchor);
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/EditorContextMenu.qml")));
    QVariantMap properties{
        {"presenter", QVariant::fromValue(this)},
        {"menuFont", QGuiApplication::font()},
    };
    auto *object = component.createWithInitialProperties(properties);
    auto *root = qobject_cast<QQuickItem *>(object);
    if (!root) {
        qWarning().noquote() << component.errorString();
        delete object;
        return false;
    }
    root->setParent(this);
    root->setParentItem(m_anchor);
    m_root = root;
    return true;
}

bool EditorContextMenuPresenter::open(std::unique_ptr<QuickMenu> menu, QPointF globalPosition) {
    if (!ensureRoot())
        return false;
    auto *anchor = m_anchor.data();
    if (!anchor || !menu)
        return false;

    // Complete the previous session before replacing its menu model.
    const QPointer<EditorContextMenuPresenter> guard(this);
    if (m_finishing) {
        finish(m_session);
    } else if (m_root) {
        emit closeRequested();
        if (m_finishing)
            finish(m_session);
    }
    if (!guard || !m_anchor || !m_anchor->window())
        return false;
    anchor = m_anchor.data();
    if (m_finishing)
        return false;

    auto previous = std::move(m_menu);
    m_menu = std::move(menu);
    m_session += 1;
    m_triggered.clear();
    m_scene = anchor->window();
    m_previousQuickFocus = m_scene ? m_scene->activeFocusItem() : nullptr;

    emit sourceMenuChanged();
    emit openRequested(anchor->mapFromGlobal(globalPosition));
    // The rebuilt rows now reference the new menu, so the previous one can go.
    previous.reset();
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
        if (source == m_menu.get())
            window->installEventFilter(this);
    }
}

void EditorContextMenuPresenter::dismissed(QObject *source, QQuickItem *) {
    const SingletonRegistry::Scope scope(m_context);
    if (auto *menu = qobject_cast<QuickMenu *>(source))
        emit menu->aboutToHide();
    if (source != m_menu.get() || m_finishing)
        return;
    m_finishing = true;
    const auto session = m_session;
    QMetaObject::invokeMethod(
        this, [this, session] { finish(session); }, Qt::QueuedConnection);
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
    m_triggered = qobject_cast<QAction *>(action);
}

bool EditorContextMenuPresenter::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Leave && m_menu)
        currentActionChanged(m_menu.get(), nullptr);
    return QObject::eventFilter(watched, event);
}

void EditorContextMenuPresenter::close() {
    if (m_finishing)
        return;
    if (m_root)
        emit closeRequested();
    if (m_finishing)
        return;
    m_finishing = true;
    const auto session = m_session;
    QMetaObject::invokeMethod(
        this, [this, session] { finish(session); }, Qt::QueuedConnection);
}

void EditorContextMenuPresenter::finish(quint64 session) {
    if (session != m_session)
        return;
    const SingletonRegistry::Scope scope(m_context);
    const QPointer<EditorContextMenuPresenter> alive(this);
    if (m_anchor && m_anchor->window() == m_scene && quickItemWindowVisible(m_anchor)) {
        auto *target = m_previousQuickFocus.data();
        PopupFocus::restore(m_scene, target && target->window() == m_scene ? target : nullptr);
        if (alive && m_triggered && m_triggered->isEnabled() && m_triggered->isVisible())
            m_triggered->trigger();
    }
    if (alive) {
        m_finishing = false;
        m_triggered.clear();
    }
}
