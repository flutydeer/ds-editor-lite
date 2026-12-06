#include "MainMenuView.h"
#include "MainMenuPopupPresenter.h"
#include "MainMenuView_p.h"
#include "NativeMainMenu.h"
#include "AppContext.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/EditorViewController.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickMenu.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/MainWindow.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QPlatformSurfaceEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopedValueRollback>
#include <QShortcut>
#include <QStyle>
#include <algorithm>
#include <utility>

namespace {
    constexpr int itemHorizontalPadding = 8;
    constexpr int itemVerticalPadding = 6;
    constexpr int overflowSafetyMargin = 4;

    struct MenuMetrics {
        const QStyle *style = QApplication::style();
        const int border = style->pixelMetric(QStyle::PM_MenuBarPanelWidth);
        const int horizontalMargin = style->pixelMetric(QStyle::PM_MenuBarHMargin);
        const int verticalMargin = style->pixelMetric(QStyle::PM_MenuBarVMargin);
        const int spacing = style->pixelMetric(QStyle::PM_MenuBarItemSpacing);
        const int iconSize = style->pixelMetric(QStyle::PM_SmallIconSize);
        int lead() const { return border + horizontalMargin + spacing; }
        int top() const { return border + verticalMargin; }
    };
}

MainMenuView::MainMenuView(MainWindow *mainWindow, QWindow *owner)
    : QObject(owner), d_ptr(new MainMenuViewPrivate(mainWindow)),
      m_font(QGuiApplication::font()), m_owner(owner), m_inWindowMenu(mainWindow != nullptr) {
    Q_D(MainMenuView);
    d->q_ptr = this;
    ObjectContext::bind(this);
    ObjectContext::bind(d);
    auto *theme = ThemeManager::instance();
    d->m_iconColor = theme->semanticColor(QStringLiteral("icon.primary"));
    d->m_iconDisabledColor = theme->semanticColor(QStringLiteral("icon.disabled"));
    if (mainWindow) {
        connect(editorViewController, &EditorViewController::activeEditTargetChanged, this,
                [d](const EditorInteraction::Target target) { d->onActiveEditTargetChanged(target); });
        connect(editorViewController, &EditorViewController::editCommandCapabilitiesChanged, this,
                [d] { d->onEditCommandCapabilitiesChanged(); });
        ObjectContext::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this,
                               [d] { d->updatePasteActionState(); });
        d->initActions();
        d->onActiveEditTargetChanged(editorViewController->activeEditTarget());
        connect(documentWorkflowController, &DocumentWorkflowController::busyChanged, this,
                [d](bool busy) {
                    for (auto *action : {d->actionNew, d->actionOpen, d->actionSave, d->actionSaveAs,
                                         d->actionImportMidi, d->actionImportDspx,
                                         d->actionImportLibreSVIP})
                        action->setEnabled(!busy);
                });
        addMenu(d->buildFileMenu());
        addMenu(d->buildEditMenu());
        addMenu(d->buildOptionsMenu());
        d->menuWindow = new QuickMenu(tr("&Window"), this);
        connect(d->menuWindow, &QuickMenu::aboutToShow, this, [d] {
            d->menuWindow->clear();
            if (auto *manager = DocumentWindowManager::instance()) {
                for (const auto &entry : manager->documents()) {
                    if (entry->closing)
                        continue;
                    auto *action = d->menuWindow->addAction(entry->window->title());
                    action->setCheckable(true);
                    action->setChecked(entry->window.get() == d->m_mainWindow);
                    connect(action, &QAction::triggered, entry->window.get(),
                            [manager, target = entry.get()] { manager->activate(*target); });
                }
            }
        });
        addMenu(d->menuWindow);
        addMenu(d->buildHelpMenu());
        d->m_overflowMenu = new QuickMenu(this);
        d->setMenuIcon(overflowAction(), QStringLiteral(":/svg/icons/more_horizontal_24_regular.svg"));
        d->retranslateOverflowUi();
    } else {
        d->initApplicationFileActions();
        auto *file = d->buildApplicationFileMenu();
        file->addSeparator();
        file->addAction(d->actionExit);
        addMenu(file);
    }
    if (owner)
        owner->installEventFilter(this);
    if (!QCoreApplication::testAttribute(Qt::AA_DontUseNativeMenuBar))
        setNativeMenuBar(true);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this, [this, d] {
        const SingletonRegistry::Scope scope(ObjectContext::of(d));
        d->retranslateUi();
        updateQuickStrip();
    });
    connect(theme, &ThemeManager::themeChanged, this, &MainMenuView::updateAppearance);
    connect(qGuiApp, &QGuiApplication::layoutDirectionChanged, this, &MainMenuView::updateQuickStrip);
}

MainMenuView::~MainMenuView() {
    setPresentationWindow(nullptr);
    m_native.reset();
    if (m_owner)
        m_owner->removeEventFilter(this);
}

void MainMenuView::addMenu(QuickMenu *menu) {
    auto *action = menu->menuAction();
    d_ptr->m_topLevelMenus.append(action);
    connect(action, &QAction::changed, this, &MainMenuView::updateQuickStrip);
}

QAction *MainMenuView::actionNew() { return d_ptr->actionNew; }
QAction *MainMenuView::actionOpen() { return d_ptr->actionOpen; }
QAction *MainMenuView::actionSave() { return d_ptr->actionSave; }
QAction *MainMenuView::actionSaveAs() { return d_ptr->actionSaveAs; }

void MainMenuView::openRecentProject(const QString &filePath) {
    const SingletonRegistry::Scope scope(ObjectContext::of(d_ptr.data()));
    d_ptr->onOpenRecentProject(filePath);
}

QuickMenu *MainMenuView::overflowMenu() const { return d_ptr->m_overflowMenu; }

QAction *MainMenuView::overflowAction() const {
    return overflowMenu() ? overflowMenu()->menuAction() : nullptr;
}

QList<QAction *> MainMenuView::topLevelMenuActions() const { return d_ptr->m_topLevelMenus; }

QList<QAction *> MainMenuView::actions() const {
    return m_quickStrip && isInWindowMenu() ? m_quickActions : topLevelMenuActions();
}

QList<QAction *> MainMenuView::overflowedMenuActions() const {
    return overflowMenu() ? overflowMenu()->actions() : QList<QAction *>();
}

bool MainMenuView::isOverflowing() const { return !overflowedMenuActions().isEmpty(); }
bool MainMenuView::isNativeMenuBar() const { return bool(m_native); }
#ifdef Q_OS_MACOS
NSMenu *MainMenuView::nativeMenu() const { return m_native ? m_native->nativeMenu() : nullptr; }
#endif
bool MainMenuView::isInWindowMenu() const { return m_inWindowMenu && !isNativeMenuBar(); }

QRect MainMenuView::actionGeometry(const QAction *action) const { return m_actionRects.value(action); }

QAction *MainMenuView::actionAt(const QPoint &position) const {
    for (auto *action : m_quickActions) {
        if (actionGeometry(action).contains(position))
            return action;
    }
    return nullptr;
}

QQuickItem *MainMenuView::menuSurface(const QuickMenu *menu) const {
    return m_popupPresenter ? m_popupPresenter->contentFor(menu) : nullptr;
}

QQuickItem *MainMenuView::quickStrip() const { return m_quickStrip; }

QWindow *MainMenuView::commandWindow() const {
    return m_presentationWindow ? m_presentationWindow.data() : m_owner.data();
}

void MainMenuView::setNativeMenuBar(bool native) {
    if (native == isNativeMenuBar())
        return;
    if (native) {
        m_native = NativeMainMenu::create(*this, topLevelMenuActions());
        if (m_native)
            m_native->attach(commandWindow());
    } else {
        m_native.reset();
    }
    updateQuickStrip();
}

void MainMenuView::setInWindowMenu(bool shown) {
    if (m_inWindowMenu != shown) {
        m_inWindowMenu = shown;
        updateQuickStrip();
    }
}

void MainMenuView::setFont(const QFont &font) {
    if (m_font != font) {
        m_font = font;
        updateQuickStrip();
    }
}

QSize MainMenuView::menuItemSize(const QAction *action) const {
    const QSize padding(2 * itemHorizontalPadding, 2 * itemVerticalPadding);
    if (action->icon().isNull())
        return QFontMetrics(m_font).size(Qt::TextShowMnemonic, action->text()) + padding;
    const int iconSize = QApplication::style()->pixelMetric(QStyle::PM_SmallIconSize);
    return QSize(iconSize, iconSize) + padding;
}

QSize MainMenuView::sizeHint() const {
    if (!isInWindowMenu())
        return {0, 0};
    const MenuMetrics metrics;
    int width = 2 * metrics.lead() + overflowSafetyMargin;
    int height = metrics.iconSize + 2 * itemVerticalPadding;
    bool first = true;
    for (const auto *action : topLevelMenuActions()) {
        if (!action->isVisible())
            continue;
        const QSize item = menuItemSize(action);
        width += item.width() + (std::exchange(first, false) ? 0 : metrics.spacing);
        height = qMax(height, item.height());
    }
    return {width, height + 2 * metrics.top()};
}

QSize MainMenuView::minimumSizeHint() const {
    const auto preferred = sizeHint();
    if (preferred.isEmpty() || !overflowAction())
        return preferred;
    const auto actions = topLevelMenuActions();
    const auto first = std::find_if(actions.cbegin(), actions.cend(),
                                    [](QAction *action) { return action->isVisible(); });
    if (first == actions.cend())
        return preferred;
    const MenuMetrics metrics;
    const int width = 2 * metrics.lead() + metrics.spacing + overflowSafetyMargin +
                      menuItemSize(*first).width() + menuItemSize(overflowAction()).width();
    return {qMin(width, preferred.width()), preferred.height()};
}

void MainMenuView::bindQuickStrip(QQuickItem &strip) {
    m_quickStrip = &strip;
    m_popupPresenter = new MainMenuPopupPresenter(*this);
    strip.setProperty("presenter", QVariant::fromValue(m_popupPresenter));
    connect(&strip, &QQuickItem::windowChanged, this, [&strip] {
        QMetaObject::invokeMethod(&strip, "dismissMenu");
    });
    connect(&strip, &QQuickItem::widthChanged, this, &MainMenuView::updateQuickStrip);
    connect(&strip, SIGNAL(menuRequested(int, bool)), this, SLOT(openQuickMenu(int, bool)));
    connect(&strip, SIGNAL(keyboardMenuRequested(int)), this, SLOT(openKeyboardMenu(int)));
    updateAppearance();
}

void MainMenuView::setPresentationWindow(QWindow *surface) {
    if (m_presentationWindow == surface && (surface || m_presentationShortcuts.isEmpty()))
        return;
    if (m_presentationWindow && m_presentationWindow != m_owner)
        m_presentationWindow->removeEventFilter(this);
    for (const auto &shortcut : std::as_const(m_presentationShortcuts))
        delete shortcut.data();
    m_presentationShortcuts.clear();
    m_presentationWindow = surface;
    if (m_quickStrip)
        m_quickStrip->setProperty("windowBlocked", surface && WindowDialogs::blocks(*surface));
    if (m_native)
        m_native->attach(commandWindow());
    if (!surface)
        return;
    if (surface != m_owner)
        surface->installEventFilter(this);
    Q_D(MainMenuView);
    const SingletonRegistry::Scope scope(ObjectContext::of(d));
    for (auto *action : d->findChildren<QAction *>()) {
        if (action->shortcutContext() != Qt::WindowShortcut || action->shortcuts().isEmpty())
            continue;
        auto *shortcut = new QShortcut(surface);
        const auto update = [shortcut, action] {
            shortcut->setKeys(action->shortcuts());
            shortcut->setEnabled(action->isEnabled() && action->isVisible());
            shortcut->setAutoRepeat(action->autoRepeat());
        };
        connect(action, &QAction::changed, shortcut, update);
        ObjectContext::connect(shortcut, &QShortcut::activated, action, &QAction::trigger);
        update();
        m_presentationShortcuts.append(shortcut);
    }
    for (auto *shortcut : d->initEditShortcuts(surface))
        m_presentationShortcuts.append(shortcut);
}

bool MainMenuView::eventFilter(QObject *watched, QEvent *event) {
    if (watched == commandWindow() && m_quickStrip &&
        (event->type() == QEvent::WindowBlocked || event->type() == QEvent::WindowUnblocked)) {
        const bool blocked = event->type() == QEvent::WindowBlocked;
        m_quickStrip->setProperty("windowBlocked", blocked);
        if (blocked)
            QMetaObject::invokeMethod(m_quickStrip, "dismissMenu");
    }
    if (watched == commandWindow() && event->type() == QEvent::PlatformSurface && m_native) {
        const auto *surface = static_cast<QPlatformSurfaceEvent *>(event);
        if (surface->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated)
            m_native->attach(commandWindow());
    }
    if (m_presentationWindow && watched == m_presentationWindow && isInWindowMenu() &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
        !WindowDialogs::blocks(*m_presentationWindow)) {
        const auto *keyEvent = static_cast<QKeyEvent *>(event);
        const int index = mnemonicIndex(QKeySequence(keyEvent->keyCombination()));
        if (index >= 0) {
            if (event->type() == QEvent::KeyPress)
                showQuickMenu(index, true);
            event->accept();
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

int MainMenuView::mnemonicIndex(const QKeySequence &shortcut) const {
    if (!shortcut.isEmpty()) {
        for (int i = 0; i < m_quickActions.size(); ++i) {
            const auto *action = m_quickActions[i];
            if (action->isEnabled() && QKeySequence::mnemonic(action->text()) == shortcut)
                return i;
        }
    }
    return -1;
}

bool MainMenuView::handleMenuBarPointer(QPointF globalPosition, bool pressed) {
    const auto *strip = quickStrip();
    if (!strip || !strip->isVisible())
        return false;
    const auto local = strip->mapFromGlobal(globalPosition);
    if (!strip->contains(local))
        return false;
    const int index = m_quickActions.indexOf(actionAt(local.toPoint()));
    if (index < 0 || (!pressed && index == strip->property("activeIndex").toInt()))
        return false;
    openQuickMenu(index, !pressed);
    return true;
}

void MainMenuView::openQuickMenu(int index, bool whileOpen) {
    const bool open = m_quickStrip && m_quickStrip->property("menuOpen").toBool();
    if (whileOpen && !open)
        return;
    if (open && index == m_quickStrip->property("activeIndex").toInt()) {
        if (!whileOpen)
            QMetaObject::invokeMethod(m_quickStrip, "dismissMenu");
        return;
    }
    showQuickMenu(index, false);
}

void MainMenuView::openKeyboardMenu(int index) { showQuickMenu(index, true); }

void MainMenuView::showQuickMenu(int index, bool keyboard) {
    if (!m_quickStrip || !m_quickStrip->isEnabled() || index < 0 || index >= m_quickActions.size())
        return;
    if (auto *window = commandWindow()) {
        if (auto *blocker = WindowDialogs::blockingWindow(*window);
            blocker && !m_popupPresenter->ownsPopup(blocker))
            return;
    }
    const auto *action = m_quickActions.at(index);
    if (action->isEnabled() && action->isVisible()) {
        if (auto *menu = QuickMenu::fromAction(action))
            QMetaObject::invokeMethod(m_quickStrip, "showMenu", Q_ARG(int, index),
                                      Q_ARG(QObject *, menu), Q_ARG(bool, keyboard));
    }
}

void MainMenuView::updateAppearance() {
    const auto *theme = ThemeManager::instance();
    d_ptr->m_iconColor = theme->semanticColor(QStringLiteral("icon.primary"));
    d_ptr->m_iconDisabledColor = theme->semanticColor(QStringLiteral("icon.disabled"));
    d_ptr->rebuildIcons();
    if (auto *strip = quickStrip()) {
        strip->setProperty("ink", theme->semanticColor(QStringLiteral("text.primary")));
        strip->setProperty("disabledInk", theme->semanticColor(QStringLiteral("control.foreground.disabled")));
        strip->setProperty("surface", theme->semanticColor(QStringLiteral("surface.window")));
        strip->setProperty("activeFill", theme->semanticColor(QStringLiteral("control.fill.default")));
        strip->setProperty("popupSurface", theme->semanticColor(QStringLiteral("surface.popup")));
        strip->setProperty("menuHover", theme->semanticColor(QStringLiteral("control.fill.hover")));
        strip->setProperty("popupBorder", theme->semanticColor(QStringLiteral("control.border.default")));
        strip->setProperty("separatorColor", theme->semanticColor(QStringLiteral("control.fill.disabled")));
        strip->setProperty("iconColor", d_ptr->m_iconColor);
    }
    updateQuickStrip();
}

void MainMenuView::updateQuickStrip() {
    auto *strip = quickStrip();
    if (!strip || m_updatingQuickStrip)
        return;
    const QScopedValueRollback guard(m_updatingQuickStrip, true);
    const bool shown = isInWindowMenu();
    const auto preferred = sizeHint();
    strip->setImplicitWidth(preferred.width());
    strip->setImplicitHeight(preferred.height());
    strip->setProperty("minimumWidth", minimumSizeHint().width());
    strip->setVisible(shown);
    m_quickActions.clear();
    m_actionRects.clear();
    if (!shown) {
        if (auto *overflow = overflowMenu())
            overflow->clear();
        QMetaObject::invokeMethod(strip, "dismissMenu");
        return;
    }

    auto visible = topLevelMenuActions();
    visible.removeIf([](const QAction *action) { return !action->isVisible(); });
    if (auto *overflow = overflowMenu()) {
        const MenuMetrics metrics;
        qsizetype count = visible.size();
        if (strip->width() < preferred.width() && count > 0) {
            const int budget = qFloor(strip->width()) - 2 * metrics.lead() -
                               overflowSafetyMargin - menuItemSize(overflowAction()).width();
            int occupied = 0;
            count = 0;
            for (const auto *action : visible) {
                occupied += menuItemSize(action).width() + metrics.spacing;
                if (occupied > budget)
                    break;
                ++count;
            }
        }
        const auto collapsed = visible.sliced(count);
        if (overflow->actions() != collapsed) {
            overflow->clear();
            for (auto *action : collapsed)
                overflow->addAction(action);
        }
        visible.resize(count);
        if (!collapsed.isEmpty())
            visible.append(overflowAction());
    }

    const MenuMetrics metrics;
    int x = metrics.lead();
    const int height = preferred.height() - 2 * metrics.top();
    QVariantList entries;
    for (auto *action : visible) {
        const int width = menuItemSize(action).width();
        const QRect position(QGuiApplication::layoutDirection() == Qt::RightToLeft
                                 ? qFloor(strip->width()) - x - width
                                 : x,
                             metrics.top(), width, height);
        const bool overflow = action == overflowAction();
        auto label = action->text();
        label.remove(u'&');
        entries.append(QVariantMap{
            {"rect", position}, {"text", action->text()}, {"enabled", action->isEnabled()},
            {"overflow", overflow}, {"accessibleText", overflow ? action->toolTip() : label}
        });
        m_quickActions.append(action);
        m_actionRects.insert(action, position);
        x += width + metrics.spacing;
    }
    if (m_quickEntries != entries) {
        m_quickEntries = entries;
        strip->setProperty("entries", entries);
    }
    strip->setProperty("menuFont", m_font);
    strip->setProperty("showMnemonics", bool(metrics.style->styleHint(QStyle::SH_UnderlineShortcut)));
}

void MainMenuViewPrivate::retranslateOverflowUi() {
    if (m_overflowMenu) {
        m_overflowMenu->setTitle(MainMenuView::tr("&More Menus"));
        m_overflowMenu->menuAction()->setToolTip(MainMenuView::tr("More Menus"));
    }
}
