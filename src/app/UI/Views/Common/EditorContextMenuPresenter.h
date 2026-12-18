#pragma once

#include <lite/Core/SingletonRegistry.h>
#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include "UI/Utils/ApplicationMenuSpec.h"
#include <memory>

class QuickMenu;
class QAction;
class QQuickWindow;
class QWindow;

class EditorContextMenuPresenter final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *sourceMenu READ sourceMenu NOTIFY sourceMenuChanged)
public:
    static void popup(std::unique_ptr<QuickMenu> menu, QQuickItem *anchor, QPointF globalPosition);

    Q_INVOKABLE ApplicationMenuSpec prepare(QObject *source);
    Q_INVOKABLE void presented(QObject *source, QQuickItem *content);
    Q_INVOKABLE void dismissed(QObject *source, QQuickItem *content);
    Q_INVOKABLE void currentActionChanged(QObject *source, QObject *action);
    Q_INVOKABLE void trigger(QObject *action);

signals:
    void openRequested(QPointF position);
    void closeRequested();
    void sourceMenuChanged();

private:
    explicit EditorContextMenuPresenter(QQuickItem &anchor);
    ~EditorContextMenuPresenter() override;
    QObject *sourceMenu() const;
    bool ensureRoot();
    bool open(std::unique_ptr<QuickMenu> menu, QPointF globalPosition);
    void close();
    void finish(quint64 session);
    bool eventFilter(QObject *watched, QEvent *event) override;

    const SingletonRegistry::Context m_context;
    std::unique_ptr<QuickMenu> m_menu;
    QPointer<QQuickItem> m_anchor;
    QPointer<QQuickItem> m_root;
    QPointer<QQuickWindow> m_scene;
    QPointer<QQuickItem> m_previousQuickFocus;
    QPointer<QAction> m_triggered;
    quint64 m_session = 0;
    bool m_finishing = false;
};
