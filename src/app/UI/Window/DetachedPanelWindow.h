#ifndef DETACHEDPANELWINDOW_H
#define DETACHEDPANELWINDOW_H

#include "EditorWorkspaceHost.h"

#include <QPointer>
#include <QString>

class MainWindow;
class MainMenuView;
class MainTitleBar;

// An independent document surface with its own taskbar entry and window state.
class DetachedPanelWindow : public EditorWorkspaceHost {
    Q_OBJECT

public:
    explicit DetachedPanelWindow(MainWindow *mainWindow, bool useNativeFrame);

    // Transfer the live editor directly between the two window hierarchies.
    void moveContentFrom(EditorWorkspaceHost &source);
    void moveContentTo(EditorWorkspaceHost &destination);
    [[nodiscard]] QWidget *contentWidget() const;
    [[nodiscard]] MainTitleBar *titleBar() const;
    [[nodiscard]] MainMenuView *menuView() const;

    // The window title is the document title plus this suffix, so the taskbar
    // entry stays distinguishable from the main window. Empty means none.
    void setTitleSuffix(const QString &suffix);

signals:
    void reattachRequested();

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void refreshWindowTitle();

    QPointer<MainWindow> m_mainWindow;
    MainMenuView *m_menuView = nullptr;
    MainTitleBar *m_titleBar = nullptr;
    QString m_titleSuffix;
};

#endif // DETACHEDPANELWINDOW_H
