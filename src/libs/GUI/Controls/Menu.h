#ifndef MENU_H
#define MENU_H

#include <QMWidgets/cmenu.h>

#include <QColor>

class QLineEdit;
class QStyleOptionMenuItem;

class Menu : public CMenu {
    Q_OBJECT
    Q_PROPERTY(QColor shortcutTextColor READ shortcutTextColor WRITE setShortcutTextColor)
    Q_PROPERTY(QColor shortcutSelectedTextColor READ shortcutSelectedTextColor WRITE
                   setShortcutSelectedTextColor)
public:
    explicit Menu(QWidget *parent = nullptr);
    explicit Menu(const QString &title, QWidget *parent = nullptr);
    static Menu *fromLineEdit(QLineEdit *editor, QWidget *parent = nullptr);
    using CMenu::exec;
    QAction *exec();
    QAction *exec(const QPoint &position, QAction *action = nullptr);

    QColor shortcutTextColor() const;
    void setShortcutTextColor(const QColor &color);
    QColor shortcutSelectedTextColor() const;
    void setShortcutSelectedTextColor(const QColor &color);
    QStyleOptionMenuItem actionStyleOption(QAction *action) const;
    int shortcutTextLeft(const QStyleOptionMenuItem &option, const QString &text) const;

protected:
    bool event(QEvent *event) override;

private:
    void paintEvent(QPaintEvent *event) override;
    void initUi();
    void updateSubMenuArrowSpace();

    QColor m_shortcutTextColor;
    QColor m_shortcutSelectedTextColor;
};

#endif // MENU_H
