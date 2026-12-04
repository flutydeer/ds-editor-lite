#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QVariantMap>

class QMenu;
class MainMenuView;
class QWidget;

class MainMenuPopupPresenter final : public QObject {
    Q_OBJECT
public:
    explicit MainMenuPopupPresenter(MainMenuView &bar);
    Q_INVOKABLE QVariantMap prepare(QObject *source);
    Q_INVOKABLE void prepareOpaqueSurface(QQuickItem *content, const QColor &color);
    Q_INVOKABLE void presented(QObject *source, QQuickItem *content);
    Q_INVOKABLE void dismissed(QObject *source, QQuickItem *content, bool closing = true);
    Q_INVOKABLE void trigger(QObject *action);
    QQuickItem *contentFor(const QMenu *source) const;
    bool ownsPopup(const QWindow *window) const;

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void restoreEditorFocus();
    MainMenuView &m_bar;
    QHash<const QMenu *, QPointer<QQuickItem>> m_open;
    QPointer<QWidget> m_previousFocus;
    QPointer<QQuickItem> m_previousQuickFocus;
};
