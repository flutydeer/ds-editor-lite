#pragma once

#include <QFont>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QScopedPointer>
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

struct MenuBarEntry {
    Q_GADGET
    Q_PROPERTY(QRect rect MEMBER rect)
    Q_PROPERTY(QString text MEMBER text)
    Q_PROPERTY(bool enabled MEMBER enabled)
    Q_PROPERTY(bool overflow MEMBER overflow)
    Q_PROPERTY(QString accessibleText MEMBER accessibleText)

public:
    QRect rect;
    QString text;
    bool enabled = false;
    bool overflow = false;
    QString accessibleText;
    bool operator==(const MenuBarEntry &) const = default;
};

class MainMenuView : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *presenter READ presenter CONSTANT)
    Q_PROPERTY(QList<MenuBarEntry> entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(QFont menuFont READ font NOTIFY menuFontChanged)
    Q_PROPERTY(int minimumWidth MEMBER m_minimumWidth NOTIFY metricsChanged)
    Q_PROPERTY(bool showMnemonics MEMBER m_showMnemonics NOTIFY metricsChanged)
    Q_PROPERTY(bool windowBlocked MEMBER m_windowBlocked NOTIFY windowBlockedChanged)

public:
    // The application menu stays available when the last document window closes.
    MainMenuView(MainWindow *document, QWindow *owner);
    ~MainMenuView() override;

    [[nodiscard]] QAction *actionNew();
    [[nodiscard]] QAction *actionOpen();
    [[nodiscard]] QAction *actionSave();
    [[nodiscard]] QAction *actionSaveAs();
    void openRecentProject(const QString &filePath);
    void prewarmQuickMenus();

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

signals:
    void entriesChanged();
    void menuFontChanged();
    void metricsChanged();
    void windowBlockedChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    friend class MainMenuPopupPresenter;
    Q_DECLARE_PRIVATE(MainMenuView)
    QScopedPointer<MainMenuViewPrivate> d_ptr;

    QObject *presenter();
    const QList<MenuBarEntry> &entries() const { return m_quickEntries; }
    void setWindowBlocked(bool blocked);
    void addMenu(QuickMenu *menu);
    void updateAppearance();
    void updateQuickStrip();
    [[nodiscard]] QSize menuItemSize(const QAction *action) const;
    [[nodiscard]] int mnemonicIndex(const QKeySequence &shortcut) const;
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
    QList<MenuBarEntry> m_quickEntries;
    int m_minimumWidth = 0;
    bool m_showMnemonics = false;
    bool m_windowBlocked = false;
    bool m_inWindowMenu = true;
    bool m_updatingQuickStrip = false;
};
