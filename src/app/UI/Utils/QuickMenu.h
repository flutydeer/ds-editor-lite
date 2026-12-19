#pragma once

#include <QList>
#include <QObject>

class QAction;
class QIcon;

class QuickMenu final : public QObject {
    Q_OBJECT
public:
    explicit QuickMenu(QObject *parent = nullptr);
    explicit QuickMenu(const QString &title, QObject *parent = nullptr);
    ~QuickMenu() override;

    void addAction(QAction *action);
    QAction *addAction(const QString &text);
    QAction *addAction(const QIcon &icon, const QString &text);
    QAction *addMenu(QuickMenu *menu);
    QuickMenu *addMenu(const QString &title);
    QAction *addSeparator();
    void removeAction(QAction *action);
    void clear();
    [[nodiscard]] QList<QAction *> actions() const { return m_actions; }
    [[nodiscard]] bool isEmpty() const { return m_actions.isEmpty(); }

    [[nodiscard]] QAction *menuAction() const { return m_menuAction; }
    [[nodiscard]] QString title() const;
    void setTitle(const QString &title);
    static QuickMenu *fromAction(const QAction *action);

signals:
    void aboutToShow();
    void aboutToHide();
    void hovered(QAction *action);
    void triggered(QAction *action);
    void actionsChanged();

private:
    void forwardTriggered();
    void forwardHovered();
    void forgetAction(QObject *action);
    QList<QAction *> m_actions;
    QAction *m_menuAction;
};
