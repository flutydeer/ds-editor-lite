#include "QuickMenu.h"

#include <QAction>

QuickMenu::QuickMenu(QObject *parent) : QuickMenu(QString(), parent) {
}

QuickMenu::QuickMenu(const QString &title, QObject *parent)
    : QObject(parent), m_menuAction(new QAction(title, this)) {
}

QuickMenu::~QuickMenu() {
    for (auto *action : m_actions) {
        disconnect(action, &QObject::destroyed, this, &QuickMenu::forgetAction);
    }
}

void QuickMenu::addAction(QAction *action) {
    if (!action || m_actions.contains(action))
        return;
    m_actions.append(action);
    connect(action, &QAction::triggered, this, &QuickMenu::forwardTriggered);
    connect(action, &QAction::hovered, this, &QuickMenu::forwardHovered);
    connect(action, &QObject::destroyed, this, &QuickMenu::forgetAction);
    emit actionsChanged();
}

QAction *QuickMenu::addAction(const QString &text) {
    auto *action = new QAction(text, this);
    addAction(action);
    return action;
}

QAction *QuickMenu::addAction(const QIcon &icon, const QString &text) {
    auto *action = new QAction(icon, text, this);
    addAction(action);
    return action;
}

QAction *QuickMenu::addMenu(QuickMenu *menu) {
    if (!menu->parent())
        menu->setParent(this);
    connect(menu, &QuickMenu::triggered, this, &QuickMenu::triggered, Qt::UniqueConnection);
    connect(menu, &QuickMenu::hovered, this, &QuickMenu::hovered, Qt::UniqueConnection);
    addAction(menu->menuAction());
    return menu->menuAction();
}

QuickMenu *QuickMenu::addMenu(const QString &title) {
    auto *menu = new QuickMenu(title, this);
    addMenu(menu);
    return menu;
}

QAction *QuickMenu::addSeparator() {
    auto *action = new QAction(this);
    action->setSeparator(true);
    addAction(action);
    return action;
}

void QuickMenu::removeAction(QAction *action) {
    if (!m_actions.removeOne(action))
        return;
    disconnect(action, &QAction::triggered, this, &QuickMenu::forwardTriggered);
    disconnect(action, &QAction::hovered, this, &QuickMenu::forwardHovered);
    disconnect(action, &QObject::destroyed, this, &QuickMenu::forgetAction);
    if (auto *menu = fromAction(action)) {
        disconnect(menu, &QuickMenu::triggered, this, &QuickMenu::triggered);
        disconnect(menu, &QuickMenu::hovered, this, &QuickMenu::hovered);
    }
    emit actionsChanged();
}

void QuickMenu::clear() {
    for (auto *action : actions()) {
        auto *menu = fromAction(action);
        removeAction(action);
        if (menu && menu->parent() == this)
            delete menu;
        else if (action->parent() == this)
            delete action;
    }
}

QString QuickMenu::title() const {
    return m_menuAction->text();
}

void QuickMenu::setTitle(const QString &title) {
    m_menuAction->setText(title);
}

QuickMenu *QuickMenu::fromAction(const QAction *action) {
    auto *menu = action ? qobject_cast<QuickMenu *>(action->parent()) : nullptr;
    return menu && menu->menuAction() == action ? menu : nullptr;
}

void QuickMenu::forwardTriggered() {
    emit triggered(qobject_cast<QAction *>(sender()));
}

void QuickMenu::forwardHovered() {
    emit hovered(qobject_cast<QAction *>(sender()));
}

void QuickMenu::forgetAction(QObject *action) {
    if (m_actions.removeIf([action](const QAction *candidate) { return candidate == action; }))
        emit actionsChanged();
}
