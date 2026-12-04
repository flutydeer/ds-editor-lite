#pragma once

#include <QList>
#include <QObject>
#include <memory>
#include <vector>

class QAction;
class QPlatformMenuBar;
class QWindow;

class NativeMainMenu final : public QObject {
public:
    static std::unique_ptr<NativeMainMenu> create(QObject &owner,
                                                   const QList<QAction *> &actions);
    ~NativeMainMenu() override;
    void attach(QWindow *window);

private:
    class Menu;
    NativeMainMenu(QObject &owner, std::unique_ptr<QPlatformMenuBar> menuBar,
                   const QList<QAction *> &actions);
    std::unique_ptr<QPlatformMenuBar> m_menuBar;
    std::vector<std::unique_ptr<Menu>> m_menus;
};
