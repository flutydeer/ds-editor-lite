#include "EditorContextMenuPresenter.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Utils/ApplicationMenuSpec.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <lite/Support/SystemUtils.h>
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
    for (auto *existing : anchor->findChildren<EditorContextMenuPresenter *>(
             QString(), Qt::FindDirectChildrenOnly)) {
        existing->close();
    }
    auto *presenter = new EditorContextMenuPresenter(*anchor, std::move(menu));
    if (!presenter->open(globalPosition))
        delete presenter;
}

EditorContextMenuPresenter::EditorContextMenuPresenter(QQuickItem &anchor,
                                                       std::unique_ptr<QuickMenu> menu)
    : QObject(&anchor), m_context(SingletonRegistry::current()), m_menu(menu.release()),
      m_anchor(&anchor), m_scene(anchor.window()),
      m_previousQuickFocus(m_scene ? m_scene->activeFocusItem() : nullptr) {
    m_menu->setParent(this);
    connect(&anchor, &QQuickItem::windowChanged, this, &EditorContextMenuPresenter::close);
    connect(&anchor, &QQuickItem::visibleChanged, this, [this] {
        if (!m_anchor || !m_anchor->isVisible())
            close();
    });
    connect(m_menu, &QObject::destroyed, this, &EditorContextMenuPresenter::close);
}

EditorContextMenuPresenter::~EditorContextMenuPresenter() {
    if (m_menu)
        disconnect(m_menu, nullptr, this, nullptr);
    delete m_root.data();
    delete m_menu.data();
}

bool EditorContextMenuPresenter::open(QPointF globalPosition) {
    auto &engine = engineFor(*m_anchor);
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/EditorContextMenu.qml")));
    const auto &theme = *ThemeManager::instance();
    QVariantMap properties{
        {"presenter", QVariant::fromValue(this)},
        {"sourceMenu", QVariant::fromValue(m_menu.data())},
        {"menuFont", QGuiApplication::font()},
        {"ink", theme.semanticColor(QStringLiteral("text.primary"))},
        {"disabledInk", theme.semanticColor(QStringLiteral("control.foreground.disabled"))},
        {"popupSurface", theme.semanticColor(QStringLiteral("surface.popup"))},
        {"menuHover", theme.semanticColor(QStringLiteral("control.fill.hover"))},
        {"popupBorder", theme.semanticColor(QStringLiteral("control.border.default"))},
        {"separatorColor", theme.semanticColor(QStringLiteral("control.fill.disabled"))},
    };
#ifdef Q_OS_WIN
    properties.insert("nativePopupFrame", SystemUtils::isWindows11() &&
                                             QGuiApplication::platformName() == QStringLiteral("windows"));
#endif
    auto *object = component.createWithInitialProperties(properties);
    m_root = qobject_cast<QQuickItem *>(object);
    if (!m_root) {
        qWarning().noquote() << component.errorString();
        delete object;
        return false;
    }
    m_root->setParent(this);
    m_root->setParentItem(m_anchor);
    return QMetaObject::invokeMethod(
        m_root, "openAt", Q_ARG(QVariant, QVariant::fromValue(m_anchor->mapFromGlobal(globalPosition))));
}

QVariantMap EditorContextMenuPresenter::prepare(QObject *source) {
    const SingletonRegistry::Scope scope(m_context);
    if (auto *menu = qobject_cast<QuickMenu *>(source)) {
        emit menu->aboutToShow();
        const auto ratio = m_scene ? m_scene->effectiveDevicePixelRatio() : 1.0;
        return applicationMenuSpec(*menu, ratio, QGuiApplication::font());
    }
    return {};
}

void EditorContextMenuPresenter::prepareOpaqueSurface(QQuickItem *content, const QColor &color) {
    auto *window = content ? content->window() : nullptr;
    if (!window || window->type() != Qt::Popup || window->handle() || color.alpha() != 255)
        return;
    window->setColor(color);
    auto format = window->format();
    format.setAlphaBufferSize(0);
    window->setFormat(format);
}

void EditorContextMenuPresenter::presented(QObject *source, QQuickItem *content) {
    const SingletonRegistry::Scope scope(m_context);
    if (!content)
        return;
    content->setObjectName(QStringLiteral("editorContextMenuContent"));
    if (auto *window = content->window(); window && window->type() == Qt::Popup) {
        ObjectContext::bind(window);
        WindowFrameUtils::applyPopupEffects(*window);
        if (source == m_menu)
            window->installEventFilter(this);
    }
}

void EditorContextMenuPresenter::dismissed(QObject *source, QQuickItem *) {
    const SingletonRegistry::Scope scope(m_context);
    if (auto *menu = qobject_cast<QuickMenu *>(source))
        emit menu->aboutToHide();
    if (source == m_menu && !m_finishing) {
        m_finishing = true;
        // Commands may open a dialog or destroy the originating editor.
        QMetaObject::invokeMethod(this, &EditorContextMenuPresenter::finish, Qt::QueuedConnection);
    }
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
        currentActionChanged(m_menu, nullptr);
    return QObject::eventFilter(watched, event);
}

void EditorContextMenuPresenter::close() {
    if (m_finishing)
        return;
    if (m_root)
        QMetaObject::invokeMethod(m_root, "closePopup");
    if (!m_finishing) {
        m_finishing = true;
        QMetaObject::invokeMethod(this, &EditorContextMenuPresenter::finish, Qt::QueuedConnection);
    }
}

void EditorContextMenuPresenter::finish() {
    const SingletonRegistry::Scope scope(m_context);
    const QPointer<EditorContextMenuPresenter> alive(this);
    if (m_anchor && m_anchor->window() == m_scene && quickItemWindowVisible(m_anchor)) {
        restoreFocus();
        if (m_triggered && m_triggered->isEnabled() && m_triggered->isVisible())
            m_triggered->trigger();
    }
    if (alive)
        deleteLater();
}

void EditorContextMenuPresenter::restoreFocus() {
    if (!m_scene || QGuiApplication::modalWindow())
        return;
    const auto *active = QGuiApplication::focusWindow();
    if (active && active != m_scene && (active->type() != Qt::Popup || active->isVisible()))
        return;
    if (QGuiApplication::applicationState() == Qt::ApplicationActive)
        m_scene->requestActivate();
    if (m_previousQuickFocus && m_previousQuickFocus->window() == m_scene &&
        m_previousQuickFocus->isVisible() && m_previousQuickFocus->isEnabled()) {
        m_previousQuickFocus->forceActiveFocus(Qt::PopupFocusReason);
    }
}
