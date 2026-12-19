#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include "UI/Utils/ApplicationMenuSpec.h"
#include <optional>

class QuickMenu;
class MainMenuView;

class MainMenuPopupPresenter final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool keyboardNavigation READ keyboardNavigation NOTIFY keyboardNavigationChanged)

public:
    explicit MainMenuPopupPresenter(MainMenuView &bar);
    bool keyboardNavigation() const { return m_keyboardCursor.has_value(); }
    Q_INVOKABLE bool request(int index, bool keyboard, bool hover = false);
    Q_INVOKABLE ApplicationMenuSpec prepare(QObject *source);
    Q_INVOKABLE void presented(QObject *source, QQuickItem *content);
    Q_INVOKABLE void dismissed(QObject *source, QQuickItem *content, bool closing = true);
    Q_INVOKABLE void trigger(QObject *action);
    QQuickItem *contentFor(const QuickMenu *source) const;
    bool ownsPopup(const QWindow *window) const;

signals:
    void menuRequested(int index, QObject *source);
    void keyboardNavigationChanged();
    void dismissRequested();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void setKeyboardNavigation(bool keyboard);
    void restoreEditorFocus();
    MainMenuView &m_bar;
    QHash<const QuickMenu *, QPointer<QQuickItem>> m_open;
    QPointer<QQuickItem> m_previousQuickFocus;
    std::optional<QPoint> m_keyboardCursor;
    bool m_hasFocusSnapshot = false;
};
