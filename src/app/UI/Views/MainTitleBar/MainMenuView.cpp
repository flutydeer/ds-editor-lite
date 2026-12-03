#include "MainMenuView.h"
#include "MainMenuPopupPresenter.h"
#include "TitleBarQuickView.h"
#include "AppContext.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/SystemUtils.h>

#include "MainMenuView_p.h"
#include "Controller/AppController.h"
#include "Controller/EditorViewController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Modules/Import/DocumentImportController.h"
#include "Modules/ProjectFormats/IProjectFormatHandler.h"
#include "Modules/ProjectFormats/ProjectFormatRegistry.h"
#include "Controller/ClipController.h"
#include "Global/ControllerGlobal.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Model/AppStatus/AppStatus.h"

#include <QClipboard>
#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QGuiApplication>
#include <QMimeData>
#include <QShortcut>
#include <QShortcutEvent>
#include <QKeyEvent>
#include <qpa/qplatformmenu.h>
#include "Modules/Extractors/MidiExtractController.h"
#include "Modules/Extractors/PitchExtractController.h"
#include <lite/History/HistoryManager.h>
#include "Controller/UndoRedoController.h"
#include <lite/GUI/Controls/Toast.h>
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "UI/Dialogs/Note/QuantizeDialog.h"
#include "UI/Window/MainWindow.h"
#include "Global/AppOptionsGlobal.h"
#include "UI/Dialogs/PackageManager/PackageManagerDialog.h"
#include <lite/GUI/Utils/IconUtils.h>
#include "UI/Dialogs/Help/AboutDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/EditorShortcutUtils.h"
#include "Utils/AppLogDirectory.h"
#include "Utils/AppDumpDirectory.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QEvent>
#include <QMenu>
#include <QStyle>
#include <QStyleOptionMenuItem>
#include <QQuickItem>
#include <QQuickWidget>
#include <QScopedValueRollback>

#include <algorithm>
#include <utility>

#include <lite/GUI/Controls/Menu.h>

namespace {

    const QSize kOverflowIconSize(16, 16);
    constexpr auto kOverflowIconPath = ":/svg/icons/more_horizontal_24_regular.svg";
    // Added to the width demand and to sizeHint(), never subtracted from the
    // available width. QMenuBar's menuRect ends at width() - fw, so reserving
    // the margin on the demand side keeps our split strictly inside Qt's own
    // geometry and QMenuBar never needs its private extension widget.
    constexpr int kOverflowSafetyMargin = 4;

} // namespace

MainMenuView::MainMenuView(MainWindow *mainWindow)
    : QMenuBar(mainWindow ? mainWindow->controls() : nullptr), d_ptr(new MainMenuViewPrivate(mainWindow)) {
    Q_D(MainMenuView);
    d->q_ptr = this;
    ObjectContext::bind(d);

    if (!mainWindow) {
        ObjectContext::bind(this);
        d->m_inWindowMenu = false;
        d->initApplicationFileActions();
        auto *file = d->buildApplicationFileMenu();
        file->addSeparator();
        file->addAction(d->actionExit);
        addMenu(file);
        d->m_topLevelMenus = {file->menuAction()};
        return;
    }

    // Preferred lets the title bar shrink the menu bar before the other chrome.
    // Our own action-based overflow then decides which trailing menus collapse.
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    connect(editorViewController, &EditorViewController::activeEditTargetChanged, this,
            [=](const EditorInteraction::Target target) { d->onActiveEditTargetChanged(target); });
    connect(editorViewController, &EditorViewController::editCommandCapabilitiesChanged, this,
            [=] { d->onEditCommandCapabilitiesChanged(); });

    ObjectContext::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this,
                           [this] { d_ptr->updatePasteActionState(); });

    d->initActions();
    d->onActiveEditTargetChanged(editorViewController->activeEditTarget());
    connect(documentWorkflowController, &DocumentWorkflowController::busyChanged, this,
            [d](const bool busy) {
                d->actionNew->setEnabled(!busy);
                d->actionOpen->setEnabled(!busy);
                d->actionSave->setEnabled(!busy);
                d->actionSaveAs->setEnabled(!busy);
                d->actionImportMidi->setEnabled(!busy);
                d->actionImportDspx->setEnabled(!busy);
                d->actionImportLibreSVIP->setEnabled(!busy);
            });
    addMenu(d->buildFileMenu());
    addMenu(d->buildEditMenu());
    addMenu(d->buildOptionsMenu());
    d->menuWindow = new Menu(tr("&Window"), this);
    connect(d->menuWindow, &QMenu::aboutToShow, this, [d] {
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
    d->initOverflowUi();
    // Observe actions through the controller so QMenuBar can disconnect its own inline handlers.
    for (auto *action : topLevelMenuActions()) {
        connect(action, &QAction::changed, d, [this] {
            updateGeometry();
            d_ptr->updateOverflow();
            updateQuickStrip();
            if (auto *host = parentWidget(); m_quickStrip && host && !host->isVisible()) {
                // The hidden controller still supplies the visible Quick title's layout hints.
                QCoreApplication::postEvent(host, new QEvent(QEvent::LayoutRequest));
            }
        });
    }
    connect(this, &QMenuBar::hovered, this, &MainMenuView::updateQuickSelection);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this] { updateQuickStrip(); });
}

MainMenuView::~MainMenuView() {
    setMnemonicWindow(nullptr);
    setPresentationWindow(nullptr);
    m_updatingQuickStrip = true;
    delete std::exchange(m_quickStrip, nullptr);
    // These QActions are owned by the private helper and by the QMenu children.
    // Detach them before QMenuBar's destructor walks its action list.
    const auto barActions = actions();
    for (auto *action : barActions)
        removeAction(action);
    if (d_ptr->m_overflowMenu) {
        const auto collapsed = d_ptr->m_overflowMenu->actions();
        for (auto *action : collapsed)
            d_ptr->m_overflowMenu->removeAction(action);
    }
}

QAction *MainMenuView::overflowAction() const {
    Q_D(const MainMenuView);
    return d->m_overflowAction.data();
}

Menu *MainMenuView::overflowMenu() const {
    Q_D(const MainMenuView);
    return d->m_overflowMenu.data();
}

QList<QAction *> MainMenuView::topLevelMenuActions() const {
    Q_D(const MainMenuView);
    QList<QAction *> result;
    for (const auto &action : d->m_topLevelMenus) {
        if (action)
            result.append(action.data());
    }
    return result;
}

QList<QAction *> MainMenuView::overflowedMenuActions() const {
    Q_D(const MainMenuView);
    return !d->m_overflowMenu.isNull() ? d->m_overflowMenu->actions() : QList<QAction *>{};
}

bool MainMenuView::isOverflowing() const {
    Q_D(const MainMenuView);
    return d->m_overflowAction && actions().contains(d->m_overflowAction.data());
}

bool MainMenuView::isInWindowMenu() const {
    Q_D(const MainMenuView);
    return d->m_inWindowMenu && !isNativeMenuBar();
}

void MainMenuView::setInWindowMenu(const bool inWindow) {
    Q_D(MainMenuView);
    if (d->m_inWindowMenu == inWindow)
        return;
    d->m_inWindowMenu = inWindow;
    // QMenuBar::setVisible ignores show requests for a native menu bar and lets
    // hide requests through, so letting Qt keep the native widget's state is
    // the only safe option here.
    if (!isNativeMenuBar())
        setVisible(inWindow);
    updateGeometry();
    d->updateOverflow();
    updateQuickStrip();
}

QSize MainMenuView::sizeHint() const {
    Q_D(const MainMenuView);
    // Outside the window the overflow split does not apply: the platform
    // measures the menu bar itself, and a native QMenuBar reports an empty
    // hint. Claiming the full inline width would push the title bar layout.
    if (!isInWindowMenu())
        return QMenuBar::sizeHint();
    return {d->fullInlineWidth(), QMenuBar::sizeHint().height()};
}

QSize MainMenuView::minimumSizeHint() const {
    Q_D(const MainMenuView);
    if (!isInWindowMenu())
        return QMenuBar::minimumSizeHint();
    return {d->minimumInlineWidth(), QMenuBar::sizeHint().height()};
}

int MainMenuView::menuItemWidth(const QAction *action) const {
    if (!action)
        return 0;
    const int iconExtent = style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, this);
    // QMenuBar only draws the icon when one is set, and measures the item by
    // the same rule. Text is kept for the mnemonic but never drawn.
    const QSize content = action->icon().isNull()
                              ? fontMetrics().size(Qt::TextShowMnemonic, action->text())
                              : QSize(iconExtent, iconExtent);
    QStyleOptionMenuItem option;
    initStyleOption(&option, action);
    return style()->sizeFromContents(QStyle::CT_MenuBarItem, &option, content, this).width();
}

bool MainMenuView::event(QEvent *event) {
    if (m_quickStrip && isInWindowMenu()) {
        if (event->type() == QEvent::Shortcut) {
            const auto key = static_cast<QShortcutEvent *>(event)->key();
            if (const int index = mnemonicIndex(key); index >= 0) {
                showQuickMenu(index, true);
                return true;
            }
        } else if (event->type() == QEvent::KeyPress) {
            const auto key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Down || key == Qt::Key_Return || key == Qt::Key_Enter ||
                key == Qt::Key_Space) {
                showQuickMenu(std::max(0, int(m_quickActions.indexOf(activeAction()))), true);
                return true;
            }
        }
    }
    const bool handled = QMenuBar::event(event);
    switch (event->type()) {
    case QEvent::Resize:
    case QEvent::ActionChanged:
    case QEvent::FontChange:
    case QEvent::StyleChange:
    case QEvent::DevicePixelRatioChange:
        d_ptr->updateOverflow();
        updateQuickStrip();
        break;
    case QEvent::Show:
    case QEvent::ActionAdded:
    case QEvent::ActionRemoved:
        updateQuickStrip();
        break;
    case QEvent::Shortcut:
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::FocusIn:
    case QEvent::FocusOut:
        updateQuickSelection();
        break;
    default:
        break;
    }
    return handled;
}

bool MainMenuView::eventFilter(QObject *watched, QEvent *event) {
    if (m_mnemonicWindow && watched == m_mnemonicWindow && isInWindowMenu() &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
        !QApplication::activePopupWidget() && !WindowDialogs::blocks(*m_mnemonicWindow)) {
        const auto *keyEvent = static_cast<QKeyEvent *>(event);
        const int index = mnemonicIndex(QKeySequence(keyEvent->keyCombination()));
        if (index >= 0) {
            if (event->type() == QEvent::KeyPress) {
                const SingletonRegistry::Scope scope(ObjectContext::of(d_ptr.data()));
                showQuickMenu(index, true);
            }
            event->accept();
            return true;
        }
    }
    return QMenuBar::eventFilter(watched, event);
}

void MainMenuView::paintEvent(QPaintEvent *event) {
    if (!m_quickStrip || !isInWindowMenu())
        QMenuBar::paintEvent(event);
}

bool MainMenuView::hoverQuickMenu(QPointF globalPosition) {
    const auto *strip = m_quickStrip ? m_quickStrip->rootObject() : nullptr;
    if (!strip || !strip->isVisible())
        return false;
    const auto local = strip->mapFromGlobal(globalPosition);
    if (!strip->contains(local))
        return false;
    const auto position = local.toPoint();
    const int index = m_quickActions.indexOf(actionAt(position));
    if (index < 0 || index == m_quickStrip->rootObject()->property("activeIndex").toInt())
        return false;
    showQuickMenu(index, false);
    return true;
}

void MainMenuView::openQuickMenu(int index, bool whileOpen) {
    if (whileOpen && !m_quickStrip->rootObject()->property("menuOpen").toBool())
        return;
    showQuickMenu(index, false);
}

QQuickItem *MainMenuView::menuSurface(const QMenu *menu) const {
    return m_popupPresenter ? m_popupPresenter->contentFor(menu) : nullptr;
}

QQuickWidget *MainMenuView::quickStripWidget() {
    if (!isInWindowMenu())
        return nullptr;
    updateQuickStrip(true);
    return m_quickStrip;
}

void MainMenuView::setPresentationWindow(QWindow *surface) {
    if (m_presentationWindow == surface && (surface || m_presentationShortcuts.isEmpty()))
        return;
    for (const auto &shortcut : std::as_const(m_presentationShortcuts))
        delete shortcut.data();
    m_presentationShortcuts.clear();
    m_presentationWindow = surface;
    if (auto *platform = platformMenuBar())
        platform->handleReparent(surface ? surface : window()->windowHandle());
    if (surface) {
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
}

void MainMenuView::setMnemonicWindow(QWindow *surface) {
    if (m_mnemonicWindow == surface)
        return;
    if (m_mnemonicWindow)
        m_mnemonicWindow->removeEventFilter(this);
    m_mnemonicWindow = surface;
    if (surface)
        surface->installEventFilter(this);
}

int MainMenuView::mnemonicIndex(const QKeySequence &shortcut) const {
    if (shortcut.isEmpty())
        return -1;
    for (int i = 0; i < m_quickActions.size(); ++i) {
        const auto *action = m_quickActions[i];
        if (action->isEnabled() && QKeySequence::mnemonic(action->text()) == shortcut)
            return i;
    }
    return -1;
}

void MainMenuView::openKeyboardMenu(int index) {
    showQuickMenu(index, true);
}

void MainMenuView::showQuickMenu(int index, bool keyboard) {
    if (index < 0 || index >= m_quickActions.size() || QApplication::activeModalWidget())
        return;
    auto *action = m_quickActions.at(index);
    if (action->isEnabled() && action->isVisible() && action->menu())
        QMetaObject::invokeMethod(m_quickStrip->rootObject(), "showMenu", Q_ARG(int, index),
                                  Q_ARG(QObject *, action->menu()), Q_ARG(bool, keyboard));
}

void MainMenuView::updateQuickSelection() {
    if (!m_quickStrip)
        return;
    auto *strip = m_quickStrip->rootObject();
    if (!strip->property("menuOpen").toBool())
        strip->setProperty("activeIndex", m_quickActions.indexOf(activeAction()));
    strip->setProperty("showMnemonics",
                       style()->styleHint(QStyle::SH_UnderlineShortcut, nullptr, this));
}

void MainMenuView::updateQuickStrip(bool createHidden) {
    if (m_updatingQuickStrip || !d_ptr || d_ptr->m_updatingOverflow)
        return;
    if (!d_ptr->m_mainWindow || !isInWindowMenu()) {
        if (m_quickStrip) {
            QMetaObject::invokeMethod(m_quickStrip->rootObject(), "dismissMenu");
            m_quickStrip->hide();
        }
        return;
    }
    if (!isVisible() && !m_quickStrip && !createHidden)
        return;
    const QScopedValueRollback guard(m_updatingQuickStrip, true);
    if (!m_quickStrip) {
        m_quickStrip = new QQuickWidget(this);
        m_quickStrip->setObjectName(QStringLiteral("mainMenuStrip"));
        m_quickStrip->setResizeMode(QQuickWidget::SizeRootObjectToView);
        m_quickStrip->setFocusPolicy(Qt::NoFocus);
        installEditorQuickIcons(*m_quickStrip->engine());
        m_quickStrip->setSource(QUrl(QStringLiteral("qrc:/ui/MainMenuStrip.qml")));
        auto *strip = m_quickStrip->rootObject();
        if (!strip)
            qFatal("The main menu strip could not be loaded");
        m_popupPresenter = new MainMenuPopupPresenter(*this);
        strip->setProperty("presenter", QVariant::fromValue(m_popupPresenter));
        TitleBarQuickView::addWidgetBackground(*m_quickStrip, *strip);
        connect(strip, &QQuickItem::windowChanged, this, [this, strip](QQuickWindow *window) {
            if (window && !m_updatingQuickStrip)
                QMetaObject::invokeMethod(strip, "dismissMenu");
        });
        connect(strip, SIGNAL(menuRequested(int, bool)), this, SLOT(openQuickMenu(int, bool)));
        connect(strip, SIGNAL(keyboardMenuRequested(int)), this, SLOT(openKeyboardMenu(int)));
    }
    QVariantList entries;
    m_quickActions.clear();
    for (auto *action : actions()) {
        const auto geometry = actionGeometry(action);
        if (!action->isVisible() || geometry.isEmpty())
            continue;
        const bool overflow = action == overflowAction();
        const auto label = overflow ? action->toolTip() : action->text().remove(QLatin1Char('&'));
        entries.append(QVariantMap{
            {"rect",           geometry           },
            {"text",           action->text()     },
            {"enabled",        action->isEnabled()},
            {"overflow",       overflow           },
            {"accessibleText", label              }
        });
        m_quickActions.append(action);
    }
    auto *strip = m_quickStrip->rootObject();
    if (m_quickEntries != entries) {
        m_quickEntries = entries;
        strip->setProperty("entries", entries);
    }
    const auto *theme = ThemeManager::instance();
    strip->setProperty("menuFont", font());
    strip->setProperty("ink", theme->semanticColor(QStringLiteral("text.primary")));
    strip->setProperty("disabledInk",
                       theme->semanticColor(QStringLiteral("control.foreground.disabled")));
    strip->setProperty("surface", theme->semanticColor(QStringLiteral("surface.window")));
    strip->setProperty("activeFill", theme->semanticColor(QStringLiteral("control.fill.default")));
    strip->setProperty("popupSurface", theme->semanticColor(QStringLiteral("surface.popup")));
    strip->setProperty("menuHover", theme->semanticColor(QStringLiteral("control.fill.hover")));
    strip->setProperty("popupBorder",
                       theme->semanticColor(QStringLiteral("control.border.default")));
    strip->setProperty("separatorColor",
                       theme->semanticColor(QStringLiteral("control.fill.disabled")));
#ifdef Q_OS_WIN
    strip->setProperty("nativePopupFrame",
                       SystemUtils::isWindows11() &&
                           QGuiApplication::platformName() == QStringLiteral("windows"));
#endif
    strip->setProperty("iconColor", iconColor());
    m_quickStrip->setGeometry(rect());
    if (m_quickStrip->isHidden() && strip->window() == m_quickStrip->quickWindow())
        m_quickStrip->show();
    updateQuickSelection();
}

QAction *MainMenuView::actionSave() {
    Q_D(MainMenuView);
    return d->actionSave;
}

QAction *MainMenuView::actionNew() {
    Q_D(MainMenuView);
    return d->actionNew;
}

QAction *MainMenuView::actionOpen() {
    Q_D(MainMenuView);
    return d->actionOpen;
}

QAction *MainMenuView::actionSaveAs() {
    Q_D(MainMenuView);
    return d->actionSaveAs;
}

void MainMenuView::openRecentProject(const QString &filePath) {
    Q_D(MainMenuView);
    d->onOpenRecentProject(filePath);
}

void MainMenuView::changeEvent(QEvent *event) {
    QMenuBar::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        d_ptr->retranslateUi();
        d_ptr->updateOverflow();
    }
}

void MainMenuViewPrivate::newOrOpen(const QStringList &paths) {
    Q_Q(MainMenuView);
    if (m_mainWindow) {
        m_mainWindow->newOrOpenProject(q, paths);
    } else if (auto *windows = DocumentWindowManager::instance();
               windows && !windows->terminating()) {
        if (paths.isEmpty())
            windows->createDocument();
        else
            windows->open(paths);
    }
}

void MainMenuViewPrivate::onOpen() {
    Q_Q(MainMenuView);
    // Build the Open filter from the registry (canOpen handlers) so newly
    // registered formats appear automatically.
    QStringList allPatterns;
    QStringList namedFilters;
    for (const auto *handler : projectFormatRegistry->handlers()) {
        if (!handler->descriptor().canOpen)
            continue;
        QStringList patterns;
        for (const auto &ext : handler->descriptor().extensions)
            patterns.append(QStringLiteral("*.%1").arg(ext));
        allPatterns.append(patterns);
        // Skip the bridge handler: its 30+ extensions would make an
        // unreadable named filter (they are all covered by All Supported Files).
        if (handler->descriptor().id == QStringLiteral("libresvip"))
            continue;
        namedFilters.append(QStringLiteral("%1 (%2)").arg(handler->descriptor().displayName,
                                                          patterns.join(QLatin1Char(' '))));
    }
    auto filter =
        MainMenuView::tr("All Supported Files (%1)").arg(allPatterns.join(QLatin1Char(' ')));
    if (!namedFilters.isEmpty())
        filter += QStringLiteral(";;") + namedFilters.join(QStringLiteral(";;"));
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    const auto files = WindowDialogs::getOpenFileNames(m_mainWindow ? q->window() : nullptr,
                                                       tr("Open"), lastDir, filter);
    if (!files.isEmpty())
        newOrOpen(files);
}

void MainMenuViewPrivate::onOpenRecentProject(const QString &filePath) {
    if (!QFile::exists(filePath)) {
        documentWorkflowController->removeRecentProjectFile(filePath);
        Toast::show(tr("File does not exist: %1").arg(filePath));
        return;
    }
    newOrOpen({filePath});
}

void MainMenuViewPrivate::onClearRecentProjects() {
    documentWorkflowController->clearRecentProjectFiles();
}

void MainMenuViewPrivate::refreshRecentProjectsMenu() {
    if (!menuRecentProjects)
        return;

    menuRecentProjects->clear();
    const auto files = documentWorkflowController->recentProjectFiles();
    if (files.isEmpty()) {
        const auto actionEmpty = menuRecentProjects->addAction(tr("(No Recent Projects)"));
        actionEmpty->setEnabled(false);
        menuRecentProjects->addSeparator();
        actionClearRecentProjects->setEnabled(false);
        menuRecentProjects->addAction(actionClearRecentProjects);
        return;
    }

    const auto count = std::min(files.size(), qsizetype{10});
    for (qsizetype i = 0; i < count; ++i) {
        const auto filePath = files.at(i);
        const auto text =
            tr("&%L1 %2").arg(static_cast<int>(i + 1)).arg(QFileInfo(filePath).fileName());
        const auto action = menuRecentProjects->addAction(text);
        action->setData(filePath);
        action->setToolTip(filePath);
        action->setStatusTip(filePath);
        connect(action, &QAction::triggered, this,
                [this, filePath] { onOpenRecentProject(filePath); });
    }
    menuRecentProjects->addSeparator();
    actionClearRecentProjects->setEnabled(true);
    menuRecentProjects->addAction(actionClearRecentProjects);
}

void MainMenuViewPrivate::onImportMidiFile() {
    Q_Q(MainMenuView);
    m_mainWindow->setWorkflowWindow(q);
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    const auto fileNames = WindowDialogs::getOpenFileNames(q, tr("Select MIDI Files"), lastDir,
                                                           tr("MIDI File (*.mid *.midi)"));
    if (fileNames.isEmpty())
        return;
    if (fileNames.size() == 1) {
        // Single-file import keeps the interactive per-file dialog.
        documentWorkflowController->requestImport(fileNames.first());
        return;
    }
    // Batch import: parse all files, then show one shared options dialog.
    documentImportController->requestImport(fileNames);
}

void MainMenuViewPrivate::onImportDspxFile() {
    Q_Q(MainMenuView);
    m_mainWindow->setWorkflowWindow(q);
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    const auto fileName = WindowDialogs::getOpenFileName(
        q, tr("Select DiffScope Project File"), lastDir, tr("DiffScope Project File (*.dspx)"));
    if (fileName.isNull())
        return;
    documentWorkflowController->requestImport(fileName);
}

void MainMenuViewPrivate::onImportLibreSVIPFile() {
    Q_Q(MainMenuView);
    m_mainWindow->setWorkflowWindow(q);
    // Collect the bridge-layer extensions from the registry so the dialog
    // stays in sync with LibreSVIPFormatHandler::descriptor().
    QStringList patterns;
    for (const auto *handler : projectFormatRegistry->handlers()) {
        if (handler->descriptor().id != QStringLiteral("libresvip"))
            continue;
        for (const auto &ext : handler->descriptor().extensions)
            patterns.append(QStringLiteral("*.%1").arg(ext));
    }
    if (patterns.isEmpty())
        return;
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    const auto fileName = WindowDialogs::getOpenFileName(
        q, tr("Select Project File"), lastDir,
        tr("Singing Project Files (%1)").arg(patterns.join(QLatin1Char(' '))));
    if (fileName.isNull())
        return;
    documentWorkflowController->requestImport(fileName);
}

void MainMenuViewPrivate::onExportMidiFile() {
    Q_Q(MainMenuView);
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    auto fileName = WindowDialogs::getSaveFileName(q, tr("Save as MIDI File"), lastDir,
                                                   tr("MIDI File (*.mid *.midi)"));
    if (fileName.isNull())
        return;
    appController->exportMidiFile(fileName);
}

void MainMenuViewPrivate::onExportAudioFile() {
    Q_Q(MainMenuView);
    const auto dialog = new AudioExportDialog(q);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

void MainMenuViewPrivate::onExportAudioAdvancedFile() {
    Q_Q(MainMenuView);
    const auto dialog = new AudioExportDialog(AudioExportDialog::Variant::Advanced, q);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

void MainMenuViewPrivate::onUndoRedoChanged(bool canUndo, const QString &undoName, bool canRedo,
                                            const QString &redoName) {
    Q_Q(MainMenuView);
    m_undoName = undoName;
    m_redoName = redoName;
    actionUndo->setEnabled(canUndo);
    actionUndo->setText(tr("&Undo") + " " + undoName);
    actionRedo->setEnabled(canRedo);
    actionRedo->setText(tr("&Redo") + " " + redoName);
}

void MainMenuViewPrivate::onActiveEditTargetChanged(const EditorInteraction::Target target) {
    if (m_editTarget == target)
        return;

    if (m_editTarget == EditorInteraction::Target::PianoRoll)
        exitClipEditorState();
    else if (m_editTarget == EditorInteraction::Target::Tracks)
        exitTracksEditorState();
    else if (m_editTarget == EditorInteraction::Target::Parameters)
        exitParametersEditorState();

    m_editTarget = target;
    if (target == EditorInteraction::Target::PianoRoll)
        enterClipEditorState();
    else if (target == EditorInteraction::Target::Tracks)
        enterTracksEditorState();
    else if (target == EditorInteraction::Target::Parameters)
        enterParametersEditorState();
}

void MainMenuViewPrivate::onEditCommandCapabilitiesChanged() {
    if (m_editTarget == EditorInteraction::Target::PianoRoll)
        updateClipEditorActionState();
}

void MainMenuViewPrivate::onSelectAll() {
    editorViewController->requestEditCommand(EditorInteraction::Command::SelectAll);
}

void MainMenuViewPrivate::onDelete() {
    editorViewController->requestEditCommand(EditorInteraction::Command::DeleteSelection);
}

void MainMenuViewPrivate::onCut() {
    editorViewController->requestEditCommand(EditorInteraction::Command::Cut);
}

void MainMenuViewPrivate::onCopy() {
    editorViewController->requestEditCommand(EditorInteraction::Command::Copy);
}

void MainMenuViewPrivate::onPaste() {
    editorViewController->requestEditCommand(EditorInteraction::Command::Paste);
}

void MainMenuViewPrivate::onExtractPitchParam() {
    const auto singingClip =
        dynamic_cast<SingingClip *>(appModel->findClipById(appStatus->activeClipId));

    if (!singingClip or singingClip->clipType() != IClip::Singing) {
        // TODO: disable when non-singing clip is selected
        Toast::show(tr("Please select a singing clip first"));
        return;
    }

    QList<AudioClip *> clips;
    for (const auto track : appModel->tracks())
        for (auto clip : track->clips())
            if (clip->clipType() == IClip::Audio) {
                auto audioClip = dynamic_cast<AudioClip *>(clip);
                Q_ASSERT(audioClip);
                clips.append(audioClip);
            }
    if (clips.isEmpty()) {
        Toast::show(tr("Please add an audio file first"));
        return;
    }

    ExtractPitchParamDialog dialog(clips, q_ptr->window());
    dialog.setWindowModality(Qt::WindowModal);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedClipId == -1) {
        qDebug() << "User canceled get pitch param from audio clip";
        return;
    }
    const auto audioClip = dynamic_cast<AudioClip *>(appModel->findClipById(dialog.selectedClipId));
    Q_ASSERT(audioClip);
    pitchExtractController->runExtractPitch(audioClip, singingClip);
}

void MainMenuViewPrivate::onOctaveUp() {
    qDebug() << "MainMenuViewPrivate::onOctaveUp";
    const auto singingClip =
        dynamic_cast<SingingClip *>(appModel->findClipById(appStatus->activeClipId));
    Q_ASSERT(singingClip);

    clipController->onMoveNotes(appStatus->selectedNotes, 0, 12);
}

void MainMenuViewPrivate::onOctaveDown() {
    qDebug() << "MainMenuViewPrivate::onOctaveDown";
    const auto singingClip =
        dynamic_cast<SingingClip *>(appModel->findClipById(appStatus->activeClipId));
    Q_ASSERT(singingClip);

    clipController->onMoveNotes(appStatus->selectedNotes, 0, -12);
}

void MainMenuViewPrivate::onQuantize() {
    QuantizeDialog dialog(q_ptr->window());
    dialog.setProjectModal();
    dialog.setQuantize(appStatus->pianoRollQuantize);
    dialog.exec();
    if (dialog.result() != QDialog::Accepted)
        return;

    clipController->onQuantizeNotes(dialog.quantize(), dialog.quantizeStart(),
                                    dialog.quantizeLength());
}

void MainMenuViewPrivate::exitApp() {
    qDebug() << "MainMenuViewPrivate::exitApp";
    appController->quit();
}

void MainMenuViewPrivate::enterClipEditorState() {
    Q_Q(MainMenuView);
    updateClipEditorActionState();
    m_clipCanSelectAllConnection =
        connect(clipController, &ClipController::canSelectAllChanged, q,
                [this] { updateClipEditorActionState(); });
    m_noteSelectionConnection =
        connect(clipController, &ClipController::hasSelectedNotesChanged, q,
                [this] { updateClipEditorActionState(); });
}

void MainMenuViewPrivate::exitClipEditorState() {
    disconnect(m_clipCanSelectAllConnection);
    m_clipCanSelectAllConnection = {};
    actionSelectAll->setEnabled(false);

    disconnect(m_noteSelectionConnection);
    m_noteSelectionConnection = {};
    actionDelete->setEnabled(false);

    actionCut->setEnabled(false);

    actionCopy->setEnabled(false);

    actionPaste->setEnabled(false);

    actionOctaveUp->setEnabled(false);

    actionOctaveDown->setEnabled(false);

    actionFillLyrics->setEnabled(false);

    actionQuantize->setEnabled(false);
}

void MainMenuViewPrivate::updateClipEditorActionState() {
    const auto supports = [](const EditorInteraction::Command command) {
        return editorViewController->supportsEditCommand(command);
    };
    const auto hasSelectedNotes = clipController->hasSelectedNotes();
    const auto noteCommandsEnabled = supports(EditorInteraction::Command::SelectAll);

    actionSelectAll->setEnabled(noteCommandsEnabled && clipController->canSelectAll());
    actionDelete->setEnabled(supports(EditorInteraction::Command::DeleteSelection) &&
                             (!noteCommandsEnabled || hasSelectedNotes));
    actionCut->setEnabled(supports(EditorInteraction::Command::Cut) && hasSelectedNotes);
    actionCopy->setEnabled(supports(EditorInteraction::Command::Copy) && hasSelectedNotes);
    actionOctaveUp->setEnabled(noteCommandsEnabled && hasSelectedNotes);
    actionOctaveDown->setEnabled(noteCommandsEnabled && hasSelectedNotes);
    actionFillLyrics->setEnabled(noteCommandsEnabled && hasSelectedNotes);
    actionQuantize->setEnabled(noteCommandsEnabled);
    updatePasteActionState();
}

void MainMenuViewPrivate::enterTracksEditorState() {
    Q_Q(MainMenuView);

    const auto hasSelectedClips = !appStatus->selectedClips.get().isEmpty();
    actionCut->setEnabled(hasSelectedClips);
    actionCopy->setEnabled(hasSelectedClips);
    actionDelete->setEnabled(hasSelectedClips);
    updatePasteActionState();
    actionSelectAll->setEnabled(true);

    m_clipSelectionConnection =
        connect(appStatus, &AppStatus::clipSelectionChanged, q, [this](const QList<int> &clips) {
            const auto hasSelection = !clips.isEmpty();
            actionCut->setEnabled(hasSelection);
            actionCopy->setEnabled(hasSelection);
            actionDelete->setEnabled(hasSelection);
        });

    actionOctaveUp->setEnabled(false);
    actionOctaveDown->setEnabled(false);
    actionFillLyrics->setEnabled(false);
}

void MainMenuViewPrivate::exitTracksEditorState() {
    disconnect(m_clipSelectionConnection);
    m_clipSelectionConnection = {};

    actionCut->setEnabled(false);
    actionCopy->setEnabled(false);
    actionDelete->setEnabled(false);
    actionPaste->setEnabled(false);
    actionSelectAll->setEnabled(false);
}

void MainMenuViewPrivate::enterParametersEditorState() {
    using EditorInteraction::Command;
    using EditorInteraction::Target;
    actionCut->setEnabled(EditorInteraction::supportsCommand(Target::Parameters, Command::Cut));
    actionCopy->setEnabled(EditorInteraction::supportsCommand(Target::Parameters, Command::Copy));
    actionPaste->setEnabled(EditorInteraction::supportsCommand(Target::Parameters, Command::Paste));
    actionSelectAll->setEnabled(
        EditorInteraction::supportsCommand(Target::Parameters, Command::SelectAll));
    actionDelete->setEnabled(
        EditorInteraction::supportsCommand(Target::Parameters, Command::DeleteSelection));
}

void MainMenuViewPrivate::exitParametersEditorState() {
    actionCut->setEnabled(false);
    actionCopy->setEnabled(false);
    actionPaste->setEnabled(false);
    actionSelectAll->setEnabled(false);
    actionDelete->setEnabled(false);
}

void MainMenuViewPrivate::updatePasteActionState() {
    if (!editorViewController->supportsEditCommand(EditorInteraction::Command::Paste)) {
        actionPaste->setEnabled(false);
        return;
    }
    const auto mimeData = QGuiApplication::clipboard()->mimeData();
    if (!mimeData) {
        actionPaste->setEnabled(false);
        return;
    }
    if (m_editTarget == EditorInteraction::Target::PianoRoll)
        actionPaste->setEnabled(mimeData->hasFormat(
            ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams)));
    else if (m_editTarget == EditorInteraction::Target::Tracks)
        actionPaste->setEnabled(
            mimeData->hasFormat(ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip)));
    else
        actionPaste->setEnabled(false);
}

void MainMenuViewPrivate::initActions() {
    initFileActions();
    initEditActions();
    initEditShortcuts();
}

void MainMenuViewPrivate::setActionShortcut(QAction *action, const QKeySequence &key,
                                            const Qt::ShortcutContext context) {
    action->setShortcut(key);
    action->setShortcutContext(context);
}

void MainMenuViewPrivate::initApplicationFileActions() {
    actionNew = new QAction(tr("&New"), this);
    setMenuIcon(actionNew, QStringLiteral(":/svg/icons/document_add_16_regular.svg"));
    setActionShortcut(actionNew, QKeySequence("Ctrl+N"), Qt::WindowShortcut);
    connect(actionNew, &QAction::triggered, this, [this] { newOrOpen(); });

    actionNewWindow = new QAction(tr("New Window"), this);
    setMenuIcon(actionNewWindow, QStringLiteral(":/svg/icons/window_new_16_regular.svg"));
    setActionShortcut(actionNewWindow, QKeySequence("Ctrl+Shift+N"), Qt::WindowShortcut);
    if (auto *windows = DocumentWindowManager::instance()) {
        connect(actionNewWindow, &QAction::triggered, windows, [windows] {
            if (!windows->terminating())
                windows->createDocument();
        });
    } else {
        actionNewWindow->setEnabled(false);
    }

    actionOpen = new QAction(tr("&Open..."), this);
    setMenuIcon(actionOpen, QStringLiteral(":/svg/icons/folder_open_16_regular.svg"));
    setActionShortcut(actionOpen, QKeySequence("Ctrl+O"), Qt::WindowShortcut);
    connect(actionOpen, &QAction::triggered, this, [this] { onOpen(); });

    actionClearRecentProjects = new QAction(tr("Clear Recent Projects"), this);
    setMenuIcon(actionClearRecentProjects, QStringLiteral(":/svg/icons/delete_16_regular.svg"));
    connect(actionClearRecentProjects, &QAction::triggered, this,
            [this] { onClearRecentProjects(); });

    actionExit = new QAction(tr("E&xit"), this);
    setMenuIcon(actionExit, QStringLiteral(":/svg/icons/arrow_exit_16_regular.svg"));
    setActionShortcut(actionExit, QKeySequence("Ctrl+Q"), Qt::WindowShortcut);
    if (auto *windows = DocumentWindowManager::instance();
        windows && windows->keepsRunningWithoutWindows()) {
        actionExit->setMenuRole(QAction::QuitRole);
    }
    connect(actionExit, &QAction::triggered, this, [this] { exitApp(); });
}

void MainMenuViewPrivate::initFileActions() {
    Q_Q(MainMenuView);
    initApplicationFileActions();
    actionClose = new QAction(tr("Close"), this);
    setMenuIcon(actionClose, QStringLiteral(":/svg/icons/dismiss_16_regular.svg"));
    setActionShortcut(actionClose, QKeySequence("Ctrl+W"), Qt::WindowShortcut);
    connect(actionClose, &QAction::triggered, this,
            [this, q, context = AppContext::instance<AppContext>()] {
                m_mainWindow->setWorkflowWindow(q);
                if (auto *manager = DocumentWindowManager::instance()) {
                    if (manager->keepsRunningWithoutWindows()) {
                        if (auto *owner = WindowDialogs::presentationWindow(q))
                            owner->close();
                    } else if (auto *document = manager->find(context)) {
                        manager->close(*document, TerminationSavePolicy::Prompt);
                    }
                } else {
                    documentWorkflowController->requestNew();
                }
            });

    // Every MainMenuView owns its action wiring. A detached panel window hosts
    // a second menu bar, so wiring these from MainWindow would leave its Save
    // commands silently inert. The rest of the file actions follow the same
    // pattern above and below.
    actionSave = new QAction(tr("&Save"), this);
    setMenuIcon(actionSave, QStringLiteral(":/svg/icons/save_16_regular.svg"));
    setActionShortcut(actionSave, QKeySequence("Ctrl+S"), Qt::WindowShortcut);
    connect(actionSave, &QAction::triggered, this, [this, q] {
        m_mainWindow->setWorkflowWindow(q);
        documentWorkflowController->requestSave();
    });

    actionSaveAs = new QAction(tr("Save &as..."), this);
    setMenuIcon(actionSaveAs, QStringLiteral(":/svg/icons/save_edit_20_regular.svg"),
                QSize(20, 20));
    setActionShortcut(actionSaveAs, QKeySequence("Ctrl+Shift+S"), Qt::WindowShortcut);
    connect(actionSaveAs, &QAction::triggered, this, [this, q] {
        m_mainWindow->setWorkflowWindow(q);
        documentWorkflowController->requestSaveAs();
    });

    actionImportMidi = new QAction(tr("MIDI file..."), this);
    setMenuIcon(actionImportMidi, QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    connect(actionImportMidi, &QAction::triggered, this, [this] { onImportMidiFile(); });

    actionImportDspx = new QAction(tr("DiffScope project file..."), this);
    setMenuIcon(actionImportDspx, QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    connect(actionImportDspx, &QAction::triggered, this, [this] { onImportDspxFile(); });

    actionImportLibreSVIP = new QAction(tr("Project file (LibreSVIP)..."), this);
    setMenuIcon(actionImportLibreSVIP, QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    connect(actionImportLibreSVIP, &QAction::triggered, this, [this] { onImportLibreSVIPFile(); });

    actionExportAudio = new QAction(tr("Audio file..."), this);
    setMenuIcon(actionExportAudio, QStringLiteral(":/svg/icons/arrow_export_16_regular.svg"));
    connect(actionExportAudio, &QAction::triggered, this, [this] { onExportAudioFile(); });
    actionExportAudioAdvanced = new QAction(tr("Audio file (advanced export)..."), this);
    connect(actionExportAudioAdvanced, &QAction::triggered, this,
            [this] { onExportAudioAdvancedFile(); });

    actionExportMidi = new QAction(tr("MIDI file..."), this);
    setMenuIcon(actionExportMidi, QStringLiteral(":/svg/icons/arrow_export_16_regular.svg"));
    connect(actionExportMidi, &QAction::triggered, this, [this] { onExportMidiFile(); });

    actionOpenPackageManager = new QAction(tr("Manage packages"), this);
    connect(actionOpenPackageManager, &QAction::triggered, this, [q] {
        auto *dialog = new PackageManagerDialog(q->window());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
    });
}

void MainMenuViewPrivate::initEditActions() {
    Q_Q(MainMenuView);
    actionUndo = new QAction(tr("&Undo"), this);
    setMenuIcon(actionUndo, QStringLiteral(":/svg/icons/arrow_undo_16_regular.svg"));
    actionUndo->setEnabled(false);
    setActionShortcut(actionUndo, QKeySequence("Ctrl+Z"), Qt::WindowShortcut);
    actionUndo->setAutoRepeat(false);
    connect(actionUndo, &QAction::triggered, undoRedoController, &UndoRedoController::requestUndo);

    actionRedo = new QAction(tr("&Redo"), this);
    setMenuIcon(actionRedo, QStringLiteral(":/svg/icons/arrow_redo_16_regular.svg"));
    actionRedo->setEnabled(false);
    setActionShortcut(actionRedo, QKeySequence("Ctrl+Y"), Qt::WindowShortcut);
    actionRedo->setAutoRepeat(false);
    connect(actionRedo, &QAction::triggered, undoRedoController, &UndoRedoController::requestRedo);
    connect(historyManager, &HistoryManager::undoRedoChanged, this,
            [this](bool canUndo, const QString &undoName, bool canRedo, const QString &redoName) {
                onUndoRedoChanged(canUndo, undoName, canRedo, redoName);
            });

    actionSelectAll = new QAction(tr("Select &all"), this);
    setMenuIcon(actionSelectAll, QStringLiteral(":/svg/icons/select_all_on_16_regular.svg"));
    setActionShortcut(actionSelectAll, QKeySequence("Ctrl+A"), Qt::WidgetShortcut);
    actionSelectAll->setEnabled(false);
    connect(actionSelectAll, &QAction::triggered, this, [this] { onSelectAll(); });

    actionDelete = new QAction(tr("&Delete"), this);
    setMenuIcon(actionDelete, QStringLiteral(":/svg/icons/delete_16_regular.svg"));
    setActionShortcut(actionDelete, Qt::Key_Delete, Qt::WidgetShortcut);
    actionDelete->setEnabled(false);
    connect(actionDelete, &QAction::triggered, this, [this] { onDelete(); });

    actionCut = new QAction(tr("Cu&t"), this);
    setMenuIcon(actionCut, QStringLiteral(":/svg/icons/cut_16_regular.svg"));
    setActionShortcut(actionCut, QKeySequence("Ctrl+X"), Qt::WidgetShortcut);
    connect(actionCut, &QAction::triggered, this, [this] { onCut(); });

    actionCopy = new QAction(tr("&Copy"), this);
    setMenuIcon(actionCopy, QStringLiteral(":/svg/icons/copy_16_regular.svg"));
    setActionShortcut(actionCopy, QKeySequence("Ctrl+C"), Qt::WidgetShortcut);
    connect(actionCopy, &QAction::triggered, this, [this] { onCopy(); });

    actionPaste = new QAction(tr("&Paste"), this);
    setMenuIcon(actionPaste, QStringLiteral(":/svg/icons/clipboard_paste_16_regular.svg"));
    setActionShortcut(actionPaste, QKeySequence("Ctrl+V"), Qt::WidgetShortcut);
    connect(actionPaste, &QAction::triggered, this, [this] { onPaste(); });

    actionOctaveUp = new QAction(tr("Move an octave up"), this);
    setActionShortcut(actionOctaveUp, QKeySequence(Qt::CTRL | Qt::Key_Up), Qt::WindowShortcut);
    connect(actionOctaveUp, &QAction::triggered, this, [this] { onOctaveUp(); });

    actionOctaveDown = new QAction(tr("Move an octave down"), this);
    setActionShortcut(actionOctaveDown, QKeySequence(Qt::CTRL | Qt::Key_Down), Qt::WindowShortcut);
    connect(actionOctaveDown, &QAction::triggered, this, [this] { onOctaveDown(); });

    actionFillLyrics = new QAction(tr("Fill lyrics..."), this);
    // TODO: 恢复工程文件图标后再补回这里的菜单图标。
    setActionShortcut(actionFillLyrics, QKeySequence("Ctrl+L"), Qt::WindowShortcut);
    actionFillLyrics->setEnabled(false);
    connect(actionFillLyrics, &QAction::triggered, clipController,
            [this, q] { clipController->onFillLyric(q); });

    actionSearchLyrics = new QAction(tr("Search lyrics..."), this);
    setMenuIcon(actionSearchLyrics, QStringLiteral(":/svg/icons/search_16_regular.svg"));
    setActionShortcut(actionSearchLyrics, QKeySequence("Ctrl+F"), Qt::WindowShortcut);
    connect(actionSearchLyrics, &QAction::triggered, clipController,
            [this, q] { clipController->onSearchLyric(q); });

    actionExtractPitchParam = new QAction(tr("Extract pitch parameter..."));
    connect(actionExtractPitchParam, &QAction::triggered, this, [this] { onExtractPitchParam(); });

    actionQuantize = new QAction(tr("Quantize..."), this);
    setActionShortcut(actionQuantize, QKeySequence("Q"), Qt::WidgetShortcut);
    actionQuantize->setEnabled(false);
    connect(actionQuantize, &QAction::triggered, this, [this] { onQuantize(); });
}

QList<QShortcut *> MainMenuViewPrivate::initEditShortcuts(QWindow *surface) {
    Q_Q(MainMenuView);
    QList<QShortcut *> shortcuts;
    auto *editor = editorViewController;
    const auto context = ObjectContext::of(this);
    const auto addShortcut = [&](const QKeySequence &key,
                                 const EditorInteraction::Command command) {
        const auto perform = [editor, command, context] {
            const SingletonRegistry::Scope scope(context);
            editor->requestEditCommand(command);
        };
        auto *shortcut = surface ? EditorShortcutUtils::addWindow(surface, key, editor, perform)
                                 : EditorShortcutUtils::addWindow(q, key, editor, perform);
        const auto updateEnabled = [shortcut, editor, command] {
            shortcut->setEnabled(editor->supportsEditCommand(command));
        };
        QObject::connect(editor, &EditorViewController::activeEditTargetChanged,
                         shortcut, [updateEnabled](EditorInteraction::Target) { updateEnabled(); });
        QObject::connect(editor, &EditorViewController::editCommandCapabilitiesChanged, shortcut,
                         updateEnabled);
        updateEnabled();
        shortcuts.append(shortcut);
    };

    addShortcut(QKeySequence::Cut, EditorInteraction::Command::Cut);
    addShortcut(QKeySequence::Copy, EditorInteraction::Command::Copy);
    addShortcut(QKeySequence::Paste, EditorInteraction::Command::Paste);
    addShortcut(QKeySequence::SelectAll, EditorInteraction::Command::SelectAll);
    addShortcut(QKeySequence::Delete, EditorInteraction::Command::DeleteSelection);
    addShortcut(QKeySequence(Qt::Key_Backspace), EditorInteraction::Command::DeleteSelection);
    return shortcuts;
}

Menu *MainMenuViewPrivate::buildApplicationFileMenu() {
    Q_Q(MainMenuView);
    menuFile = new Menu(tr("&File"), q);
    menuFile->addAction(actionNew);
    menuFile->addAction(actionNewWindow);
    menuFile->addAction(actionOpen);

    menuRecentProjects = new Menu(tr("Recent Projects"), q);
    connect(menuRecentProjects, &Menu::aboutToShow, this, [this] { refreshRecentProjectsMenu(); });
    connect(documentWorkflowController, &DocumentWorkflowController::recentProjectFilesChanged,
            this, [this] { refreshRecentProjectsMenu(); });
    refreshRecentProjectsMenu();
    menuFile->addMenu(menuRecentProjects);
    return menuFile;
}

Menu *MainMenuViewPrivate::buildFileMenu() {
    Q_Q(MainMenuView);
    buildApplicationFileMenu();
    menuFile->addAction(actionClose);

    menuFile->addSeparator();
    menuFile->addAction(actionSave);
    menuFile->addAction(actionSaveAs);

    menuFile->addSeparator();

    menuImport = new Menu(tr("Import"), q);
    setMenuIcon(menuImport->menuAction(),
                QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    menuImport->addAction(actionImportMidi);
    menuImport->addAction(actionImportDspx);
    menuImport->addAction(actionImportLibreSVIP);
    menuFile->addMenu(menuImport);

    menuExport = new Menu(tr("Export"), q);
    setMenuIcon(menuExport->menuAction(),
                QStringLiteral(":/svg/icons/arrow_export_16_regular.svg"));
    menuExport->addAction(actionExportAudio);
    menuExport->addAction(actionExportAudioAdvanced);
    menuExport->addAction(actionExportMidi);
    menuFile->addMenu(menuExport);

    menuFile->addSeparator();

    menuFile->addAction(actionOpenPackageManager);
    menuFile->addSeparator();

    menuFile->addAction(actionExit);
    return menuFile;
}

Menu *MainMenuViewPrivate::buildEditMenu() {
    Q_Q(MainMenuView);
    menuEdit = new Menu(tr("&Edit"), q);
    menuEdit->addAction(actionUndo);
    menuEdit->addAction(actionRedo);

    menuEdit->addSeparator();

    menuEdit->addAction(actionSelectAll);
    menuEdit->addAction(actionDelete);

    menuEdit->addSeparator();

    menuEdit->addAction(actionCut);
    menuEdit->addAction(actionCopy);
    menuEdit->addAction(actionPaste);

    menuEdit->addSeparator();

    menuEdit->addAction(actionOctaveUp);
    menuEdit->addAction(actionOctaveDown);

    menuEdit->addSeparator();

    menuEdit->addAction(actionQuantize);

    menuEdit->addSeparator();

    menuEdit->addAction(actionFillLyrics);
    menuEdit->addAction(actionSearchLyrics);

    menuEdit->addSeparator();

    menuEdit->addAction(actionExtractPitchParam);
    return menuEdit;
}

Menu *MainMenuViewPrivate::buildOptionsMenu() {
    Q_Q(MainMenuView);
    // A menu bar reports which top-level window hosts it, so the options dialog
    // can be parented to that window and stay above it. Resolve the host when
    // the action fires: at construction time this menu bar is still parented to
    // MainWindow and only later gets reparented into the detached window's
    // title bar.
    const auto openOptions = [this, q](const AppOptionsGlobal::Option option) {
        m_mainWindow->openAppOptions(option, q->window());
    };

    actionGeneralOptions = new QAction(tr("&General..."), this);
    setMenuIcon(actionGeneralOptions, QStringLiteral(":/svg/icons/settings_16_regular.svg"));
    connect(actionGeneralOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::General); });
    actionAudioSettings = new QAction(tr("&Audio..."), this);
    setMenuIcon(actionAudioSettings, QStringLiteral(":/svg/icons/speaker_2_16_regular.svg"));
    connect(actionAudioSettings, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Audio); });
    actionMidiSettings = new QAction(tr("&MIDI..."), this);
    setMenuIcon(actionMidiSettings, QStringLiteral(":/svg/icons/midi_16_regular.svg"));
    connect(actionMidiSettings, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Midi); });
    actionAppearanceOptions = new QAction(tr("A&ppearance..."), this);
    setMenuIcon(actionAppearanceOptions, QStringLiteral(":/svg/icons/color_16_regular.svg"));
    connect(actionAppearanceOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Appearance); });
    // const auto actionLanguageOptions = new QAction(tr("&Language..."), this);
    // connect(actionLanguageOptions, &QAction::triggered, this, [] {
    //     AppOptionsDialog dialog(AppOptionsGlobal::Option::Language);
    //     dialog.exec();
    // });
    actionInferenceOptions = new QAction(tr("&Inference..."), this);
    setMenuIcon(actionInferenceOptions, QStringLiteral(":/svg/icons/sparkle_16_regular.svg"));
    connect(actionInferenceOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Inference); });
    actionAutomationOptions = new QAction(tr("A&utomation..."), this);
    setMenuIcon(actionAutomationOptions, QStringLiteral(":/svg/icons/flow_16_regular.svg"));
    connect(actionAutomationOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Automation); });
    actionDeveloperOptions = new QAction(tr("&Developer Options..."), this);
    setMenuIcon(actionDeveloperOptions, QStringLiteral(":/svg/icons/code_16_regular.svg"));
    connect(actionDeveloperOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::DeveloperOptions); });

    menuOptions = new Menu(tr("&Options"), q);
    menuOptions->addAction(actionGeneralOptions);
    menuOptions->addAction(actionAudioSettings);
    menuOptions->addAction(actionMidiSettings);
    menuOptions->addAction(actionAppearanceOptions);
    // menuOptions->addAction(actionLanguageOptions);
    menuOptions->addAction(actionInferenceOptions);
    menuOptions->addAction(actionAutomationOptions);
    menuOptions->addSeparator();
    menuOptions->addAction(actionDeveloperOptions);
    return menuOptions;
}

Menu *MainMenuViewPrivate::buildHelpMenu() {
    Q_Q(MainMenuView);
    actionCheckForUpdates = new QAction(tr("Check for updates"), this);
    setMenuIcon(actionCheckForUpdates, QStringLiteral(":/svg/icons/info_16_regular.svg"));
    connect(actionCheckForUpdates, &QAction::triggered, this,
            [=] { Toast::show(tr("You are already up to date")); });
    actionAbout = new QAction(tr("About..."), this);
    setMenuIcon(actionAbout, QStringLiteral(":/svg/icons/info_16_regular.svg"));
    connect(actionAbout, &QAction::triggered, this, [this] {
        auto *dialog = new AboutDialog(q_ptr->window());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
    });

    actionOpenLogFolder = new QAction(tr("Open Log Folder..."), this);
    setMenuIcon(actionOpenLogFolder, QStringLiteral(":/svg/icons/folder_open_16_regular.svg"));
    connect(actionOpenLogFolder, &QAction::triggered, this,
            [] { AppLogDirectory::openLogDirectory(); });

    actionOpenDumpFolder = new QAction(tr("Open Dump Folder..."), this);
    setMenuIcon(actionOpenDumpFolder, QStringLiteral(":/svg/icons/folder_open_16_regular.svg"));
    connect(actionOpenDumpFolder, &QAction::triggered, this,
            [] { AppDumpDirectory::openDumpDirectory(); });

    menuHelp = new Menu(tr("&Help"), q);
    menuHelp->addAction(actionCheckForUpdates);
    menuHelp->addAction(actionAbout);
    menuHelp->addAction(actionOpenLogFolder);
    menuHelp->addAction(actionOpenDumpFolder);
    return menuHelp;
}

void MainMenuViewPrivate::retranslateUi() {
    actionNew->setText(tr("&New"));
    actionNewWindow->setText(tr("New Window"));
    actionOpen->setText(tr("&Open..."));
    actionClearRecentProjects->setText(tr("Clear Recent Projects"));
    actionExit->setText(tr("E&xit"));
    menuFile->setTitle(tr("&File"));
    menuRecentProjects->setTitle(tr("Recent Projects"));
    refreshRecentProjectsMenu();
    if (!m_mainWindow)
        return;
    menuWindow->setTitle(MainMenuView::tr("&Window"));
    actionClose->setText(tr("Close"));
    m_undoName = historyManager->undoActionName();
    m_redoName = historyManager->redoActionName();
    actionSave->setText(tr("&Save"));
    actionSaveAs->setText(tr("Save &as..."));
    actionImportMidi->setText(tr("MIDI file..."));
    actionImportDspx->setText(tr("DiffScope project file..."));
    actionImportLibreSVIP->setText(tr("Project file (LibreSVIP)..."));
    actionExportAudio->setText(tr("Audio file..."));
    actionExportAudioAdvanced->setText(tr("Audio file (advanced export)..."));
    actionExportMidi->setText(tr("MIDI file..."));
    actionOpenPackageManager->setText(tr("Manage packages"));

    actionUndo->setText(tr("&Undo") + " " + m_undoName);
    actionRedo->setText(tr("&Redo") + " " + m_redoName);
    actionSelectAll->setText(tr("Select &all"));
    actionDelete->setText(tr("&Delete"));
    actionCut->setText(tr("Cu&t"));
    actionCopy->setText(tr("&Copy"));
    actionPaste->setText(tr("&Paste"));
    actionOctaveUp->setText(tr("Move an octave up"));
    actionOctaveDown->setText(tr("Move an octave down"));
    actionQuantize->setText(tr("Quantize..."));
    actionFillLyrics->setText(tr("Fill lyrics..."));
    actionSearchLyrics->setText(tr("Search lyrics..."));
    actionExtractPitchParam->setText(tr("Extract pitch parameter..."));

    actionGeneralOptions->setText(tr("&General..."));
    actionAudioSettings->setText(tr("&Audio..."));
    actionMidiSettings->setText(tr("&MIDI..."));
    actionAppearanceOptions->setText(tr("A&ppearance..."));
    actionInferenceOptions->setText(tr("&Inference..."));
    actionAutomationOptions->setText(tr("A&utomation..."));
    actionDeveloperOptions->setText(tr("&Developer Options..."));
    actionCheckForUpdates->setText(tr("Check for updates"));
    actionAbout->setText(tr("About..."));
    actionOpenLogFolder->setText(tr("Open Log Folder..."));
    actionOpenDumpFolder->setText(tr("Open Dump Folder..."));

    menuImport->setTitle(tr("Import"));
    menuExport->setTitle(tr("Export"));
    menuEdit->setTitle(tr("&Edit"));
    menuOptions->setTitle(tr("&Options"));
    menuHelp->setTitle(tr("&Help"));
    retranslateOverflowUi();
}

void MainMenuViewPrivate::initOverflowUi() {
    Q_Q(MainMenuView);
    m_topLevelMenus = {menuFile->menuAction(), menuEdit->menuAction(), menuOptions->menuAction(),
                       menuWindow->menuAction(), menuHelp->menuAction()};

    // A plain QAction with an icon is measured and drawn by QMenuBar itself.
    // The mnemonic stays available for Alt navigation even though the icon
    // replaces the text on screen.
    m_overflowAction = new QAction(this);
    m_overflowMenu = new Menu(q);
    m_overflowAction->setMenu(m_overflowMenu);

    refreshOverflowIcon();
    retranslateOverflowUi();
    updateOverflow();
}

void MainMenuViewPrivate::refreshOverflowIcon() {
    if (!m_overflowAction)
        return;
    m_overflowAction->setIcon(IconUtils::createTintedSvgIcon(
        QString::fromLatin1(kOverflowIconPath), kOverflowIconSize, m_iconColor,
        m_iconDisabledColor));
}

void MainMenuViewPrivate::retranslateOverflowUi() {
    if (!m_overflowAction)
        return;
    m_overflowAction->setText(MainMenuView::tr("&More Menus"));
    m_overflowAction->setToolTip(MainMenuView::tr("More Menus"));
}

int MainMenuViewPrivate::inlineRightEdge(const QList<QAction *> &items, int start,
                                        int spacing) const {
    Q_Q(const MainMenuView);
    int x = start;
    int lastRight = start;
    for (auto *item : items) {
        lastRight = x + q->menuItemWidth(item);
        x = lastRight + spacing;
    }
    return items.isEmpty() ? start : lastRight;
}

int MainMenuViewPrivate::fullInlineWidth() const {
    Q_Q(const MainMenuView);
    const auto *style = q->style();
    const int fw = style->pixelMetric(QStyle::PM_MenuBarPanelWidth, nullptr, q);
    const int hmargin = style->pixelMetric(QStyle::PM_MenuBarHMargin, nullptr, q);
    const int spacing = style->pixelMetric(QStyle::PM_MenuBarItemSpacing, nullptr, q);
    const int start = fw + hmargin + spacing;
    // sizeHint() must include the same margin that updateOverflow() adds to
    // its demand. Otherwise the title bar grants exactly the full width and
    // our own split still collapses the last menu (notably on the Windows
    // native style, where both hmargin and itemSpacing are zero).
    return inlineRightEdge(q->topLevelMenuActions(), start, spacing) + fw + hmargin + spacing +
           kOverflowSafetyMargin;
}

int MainMenuViewPrivate::minimumInlineWidth() const {
    Q_Q(const MainMenuView);
    const auto *style = q->style();
    const int fw = style->pixelMetric(QStyle::PM_MenuBarPanelWidth, nullptr, q);
    const int hmargin = style->pixelMetric(QStyle::PM_MenuBarHMargin, nullptr, q);
    const int spacing = style->pixelMetric(QStyle::PM_MenuBarItemSpacing, nullptr, q);
    const int start = fw + hmargin + spacing;
    QList<QAction *> minimal;
    if (!m_topLevelMenus.isEmpty())
        minimal.append(m_topLevelMenus.first().data());
    if (m_overflowAction)
        minimal.append(m_overflowAction.data());
    return inlineRightEdge(minimal, start, spacing) + fw + hmargin + spacing +
           kOverflowSafetyMargin;
}

void MainMenuViewPrivate::updateOverflow() {
    Q_Q(MainMenuView);
    if (m_updatingOverflow || !m_overflowAction || !m_overflowMenu ||
        m_topLevelMenus.isEmpty())
        return;

    // A menu bar owned by the platform, or hidden by the title bar, has no
    // width budget of its own. Keep every top-level menu on the bar: on macOS
    // removeAction() reaches QMenuBar::actionEvent, which removes that menu
    // from the platform menu bar, so collapsing here would empty the system
    // menu bar instead of shrinking anything on screen.
    if (!q->isInWindowMenu()) {
        if (m_keepCount == m_topLevelMenus.size())
            return;
        m_updatingOverflow = true;
        syncOverflowActions(m_topLevelMenus.size());
        m_updatingOverflow = false;
        return;
    }

    const auto *style = q->style();
    const int fw = style->pixelMetric(QStyle::PM_MenuBarPanelWidth, nullptr, q);
    const int hmargin = style->pixelMetric(QStyle::PM_MenuBarHMargin, nullptr, q);
    const int spacing = style->pixelMetric(QStyle::PM_MenuBarItemSpacing, nullptr, q);
    const int start = fw + hmargin + spacing;
    // QMenuBar's menuRect ends at width() - fw. The margin is applied to the
    // demand below instead, which keeps this boundary identical to Qt's.
    const int rightEdge = q->width() - fw;
    const int buttonWidth = q->menuItemWidth(m_overflowAction.data());

    const auto fits = [&](int keepCount) {
        int x = start;
        for (int i = 0; i < keepCount; ++i) {
            x += q->menuItemWidth(m_topLevelMenus.at(i).data());
            x += spacing;
        }
        const int lastRight = x - spacing;
        // With everything inline the ellipsis action is absent. Otherwise it
        // takes the slot after the last inline menu, one item spacing away.
        const int required = keepCount == m_topLevelMenus.size()
                                 ? lastRight
                                 : lastRight + spacing + buttonWidth;
        return required + kOverflowSafetyMargin <= rightEdge;
    };

    int keepCount = m_topLevelMenus.size();
    if (!fits(keepCount)) {
        // Collapse from the right. Every pass starts from the full menu set,
        // so widening restores at exactly the same threshold with no hysteresis.
        for (int candidate = m_topLevelMenus.size() - 1; candidate >= 0; --candidate) {
            keepCount = candidate;
            if (fits(candidate))
                break;
        }
    }
    // Rebuilding both lists removes and re-adds every menu action, and each of
    // those reaches the platform menu bar. Only do it when the split moved.
    if (keepCount == m_keepCount)
        return;
    m_updatingOverflow = true;
    syncOverflowActions(keepCount);
    m_updatingOverflow = false;
}

void MainMenuViewPrivate::syncOverflowActions(int keepCount) {
    Q_Q(MainMenuView);
    // Rebuild both lists from the plan. No copies and no proxy actions: these
    // are the original menuAction() objects of the four top-level menus.
    const auto barActions = q->actions();
    for (auto *action : barActions)
        q->removeAction(action);
    const auto collapsed = m_overflowMenu->actions();
    for (auto *action : collapsed)
        m_overflowMenu->removeAction(action);

    for (int i = 0; i < keepCount; ++i)
        q->addAction(m_topLevelMenus.at(i).data());
    if (keepCount < m_topLevelMenus.size())
        q->addAction(m_overflowAction.data());
    for (int i = keepCount; i < m_topLevelMenus.size(); ++i)
        m_overflowMenu->addAction(m_topLevelMenus.at(i).data());
    m_keepCount = keepCount;
}

void MainMenuViewPrivate::setMenuIcon(QAction *action, const QString &path, const QSize &size) {
    action->setIcon(IconUtils::createTintedSvgIcon(path, size, m_iconColor, m_iconDisabledColor));
    m_tintedActions.insert(action, {path, size});
}

void MainMenuViewPrivate::rebuildIcons() {
    for (auto it = m_tintedActions.constBegin(); it != m_tintedActions.constEnd(); ++it)
        it.key()->setIcon(IconUtils::createTintedSvgIcon(it.value().first, it.value().second,
                                                         m_iconColor, m_iconDisabledColor));
    refreshOverflowIcon();
}

QColor MainMenuView::iconColor() const {
    Q_D(const MainMenuView);
    return d->m_iconColor;
}

void MainMenuView::setIconColor(const QColor &color) {
    Q_D(MainMenuView);
    if (d->m_iconColor == color)
        return;
    d->m_iconColor = color;
    d->rebuildIcons();
}

QColor MainMenuView::iconDisabledColor() const {
    Q_D(const MainMenuView);
    return d->m_iconDisabledColor;
}

void MainMenuView::setIconDisabledColor(const QColor &color) {
    Q_D(MainMenuView);
    if (d->m_iconDisabledColor == color)
        return;
    d->m_iconDisabledColor = color;
    d->rebuildIcons();
}
