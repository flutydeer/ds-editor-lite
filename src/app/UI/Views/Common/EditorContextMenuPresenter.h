#pragma once

#include <lite/Core/SingletonRegistry.h>
#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QVariantMap>
#include <memory>

class Menu;
class QuickMenu;
class QAction;
class QQuickWindow;
class QWidget;
class QWindow;

class EditorContextMenuPresenter final : public QObject {
    Q_OBJECT
public:
    static void popup(std::unique_ptr<Menu> menu, QQuickItem *anchor, QPointF globalPosition);
    static void popup(std::unique_ptr<QuickMenu> menu, QQuickItem *anchor, QPointF globalPosition);

    Q_INVOKABLE QVariantMap prepare(QObject *source);
    Q_INVOKABLE void prepareOpaqueSurface(QQuickItem *content, const QColor &color);
    Q_INVOKABLE void presented(QObject *source, QQuickItem *content);
    Q_INVOKABLE void dismissed(QObject *source, QQuickItem *content);
    Q_INVOKABLE void currentActionChanged(QObject *source, QObject *action);
    Q_INVOKABLE void trigger(QObject *action);

private:
    explicit EditorContextMenuPresenter(QQuickItem &anchor, std::unique_ptr<QObject> menu);
    ~EditorContextMenuPresenter() override;
    static void popupModel(std::unique_ptr<QObject> menu, QQuickItem *anchor, QPointF globalPosition);
    bool open(QPointF globalPosition);
    void close();
    void finish();
    void restoreFocus();
    bool eventFilter(QObject *watched, QEvent *event) override;

    const SingletonRegistry::Context m_context;
    QPointer<QObject> m_menu;
    QPointer<QQuickItem> m_anchor;
    QPointer<QQuickItem> m_root;
    QPointer<QQuickWindow> m_scene;
    QPointer<QWindow> m_owner;
    QPointer<QWidget> m_previousWidget;
    QPointer<QQuickItem> m_previousQuickFocus;
    QPointer<QAction> m_triggered;
    bool m_finishing = false;
};
