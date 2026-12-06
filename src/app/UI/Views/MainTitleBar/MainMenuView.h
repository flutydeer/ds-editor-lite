#pragma once

#include <QFont>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QScopedPointer>
#include <QVariantList>
#include <memory>

class QAction;
class QKeySequence;
class MainMenuViewPrivate;
class MainMenuPopupPresenter;
class MainWindow;
class NativeMainMenu;
class QuickMenu;
class QQuickItem;
class QShortcut;
class QWindow;
#ifdef Q_OS_MACOS
Q_FORWARD_DECLARE_OBJC_CLASS(NSMenu);
#endif

class MainMenuView : public QObject {
    Q_OBJECT
public:
    // The application menu stays available when the last document window closes.
    MainMenuView(MainWindow *document, QWindow *owner);
    ~MainMenuView() override;

    [[nodiscard]] QAction *actionNew();
    [[nodiscard]] QAction *actionOpen();
    [[nodiscard]] QAction *actionSave();
    [[nodiscard]] QAction *actionSaveAs();
    void openRecentProject(const QString &filePath);

    [[nodiscard]] QAction *overflowAction() const;
    [[nodiscard]] QuickMenu *overflowMenu() const;
    [[nodiscard]] QList<QAction *> actions() const;
    [[nodiscard]] QList<QAction *> topLevelMenuActions() const;
    [[nodiscard]] QList<QAction *> overflowedMenuActions() const;
    [[nodiscard]] bool isOverflowing() const;
    [[nodiscard]] QRect actionGeometry(const QAction *action) const;
    [[nodiscard]] QAction *actionAt(const QPoint &position) const;
    [[nodiscard]] bool isInWindowMenu() const;
    [[nodiscard]] bool isNativeMenuBar() const;
#ifdef Q_OS_MACOS
    [[nodiscard]] NSMenu *nativeMenu() const;
#endif
    [[nodiscard]] QQuickItem *menuSurface(const QuickMenu *menu) const;
    [[nodiscard]] QQuickItem *quickStrip() const;
    [[nodiscard]] QWindow *commandWindow() const;

    void bindQuickStrip(QQuickItem &strip);
    void setPresentationWindow(QWindow *surface);
    void setNativeMenuBar(bool native);
    void setInWindowMenu(bool shown);
    void setFont(const QFont &font);
    [[nodiscard]] const QFont &font() const { return m_font; }
    [[nodiscard]] QSize sizeHint() const;
    [[nodiscard]] QSize minimumSizeHint() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void openQuickMenu(int index, bool whileOpen);
    void openKeyboardMenu(int index);

private:
    friend class MainMenuPopupPresenter;
    Q_DECLARE_PRIVATE(MainMenuView)
    QScopedPointer<MainMenuViewPrivate> d_ptr;

    void addMenu(QuickMenu *menu);
    void updateAppearance();
    void updateQuickStrip();
    [[nodiscard]] QSize menuItemSize(const QAction *action) const;
    [[nodiscard]] int mnemonicIndex(const QKeySequence &shortcut) const;
    void showQuickMenu(int index, bool keyboard);
    bool handleMenuBarPointer(QPointF globalPosition, bool pressed);

    QFont m_font;
    QPointer<QWindow> m_owner;
    QPointer<QWindow> m_presentationWindow;
    std::unique_ptr<NativeMainMenu> m_native;
    QPointer<QQuickItem> m_quickStrip;
    MainMenuPopupPresenter *m_popupPresenter = nullptr;
    QList<QPointer<QShortcut>> m_presentationShortcuts;
    QList<QAction *> m_quickActions;
    QHash<const QAction *, QRect> m_actionRects;
    QVariantList m_quickEntries;
    bool m_inWindowMenu = true;
    bool m_updatingQuickStrip = false;
};
