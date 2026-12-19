#include "NativeMainMenu.h"
#include "UI/Utils/QuickMenu.h"

#include <lite/Support/ObjectContext.h>
#include <QAction>
#include <QActionGroup>
#include <QWindow>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformmenu.h>
#include <qpa/qplatformmenu_p.h>
#include <qpa/qplatformtheme.h>
#include <map>

class NativeMainMenu::Menu final : public QObject {
public:
    Menu(QPlatformMenu *platform, QuickMenu &model, const SingletonRegistry::Context &context)
        : m_platform(platform), m_model(model), m_context(context) {
        auto *heading = model.menuAction();
        m_platform->setTag(reinterpret_cast<quintptr>(heading));
        refreshHeading();
        syncActions();
        connect(&model, &QuickMenu::actionsChanged, this, &Menu::syncActions);
        connect(platform, &QPlatformMenu::aboutToShow, this, [this] {
            const SingletonRegistry::Scope scope(m_context);
            emit m_model.aboutToShow();
        });
        connect(platform, &QPlatformMenu::aboutToHide, this, [this] {
            const SingletonRegistry::Scope scope(m_context);
            emit m_model.aboutToHide();
        });
    }

    ~Menu() override {
        for (auto &[action, row] : m_rows)
            m_platform->removeMenuItem(row.item.get());
    }

    QPlatformMenu *platform() const { return m_platform.get(); }

    void refreshHeading() {
        const auto *heading = m_model.menuAction();
        m_platform->setText(heading->text());
        m_platform->setIcon(heading->icon());
        m_platform->setEnabled(heading->isEnabled());
        m_platform->setVisible(heading->isVisible());
    }

private:
    struct Row {
        std::unique_ptr<Menu> children;
        std::unique_ptr<QPlatformMenuItem> item;
    };

    static void updateItem(QPlatformMenuItem &item, const QAction &action) {
        item.setText(action.text());
        item.setIsSeparator(action.isSeparator());
        item.setIcon(action.isIconVisibleInMenu() ? action.icon() : QIcon());
        item.setIconSize(16);
        item.setVisible(action.isVisible());
        item.setShortcut(action.shortcut());
        item.setCheckable(action.isCheckable());
        item.setChecked(action.isChecked());
        item.setHasExclusiveGroup(action.actionGroup() && action.actionGroup()->isExclusive());
        item.setFont(action.font());
        item.setRole(static_cast<QPlatformMenuItem::MenuRole>(action.menuRole()));
        item.setEnabled(action.isEnabled());
    }

    Row createRow(QAction *action) {
        Row row;
        row.item.reset(m_platform->createMenuItem());
        if (!row.item)
            row.item.reset(QGuiApplicationPrivate::platformTheme()->createPlatformMenuItem());
        if (!row.item)
            return row;
        auto *item = row.item.get();
        item->setTag(reinterpret_cast<quintptr>(action));
        if (auto *children = QuickMenu::fromAction(action)) {
            auto *native = m_platform->createSubMenu();
            if (!native)
                native = QGuiApplicationPrivate::platformTheme()->createPlatformMenu();
            if (native) {
                row.children = std::make_unique<Menu>(native, *children, m_context);
                item->setMenu(native);
            }
        }
        updateItem(*item, *action);
        connect(item, &QPlatformMenuItem::activated, action, [context = m_context, action] {
            const SingletonRegistry::Scope scope(context);
            if (action->isEnabled() && action->isVisible())
                action->trigger();
        }, Qt::QueuedConnection);
        connect(item, &QPlatformMenuItem::hovered, action, &QAction::hover, Qt::QueuedConnection);
        connect(action, &QAction::changed, item, [this, action, item] {
            updateItem(*item, *action);
            if (const auto it = m_rows.find(action); it != m_rows.end() && it->second.children)
                it->second.children->refreshHeading();
            m_platform->syncMenuItem(item);
            m_platform->syncSeparatorsCollapsible(true);
        });
        return row;
    }

    void syncActions() {
        const auto actions = m_model.actions();
        for (auto it = m_rows.begin(); it != m_rows.end();) {
            if (actions.contains(it->first)) {
                ++it;
            } else {
                m_platform->removeMenuItem(it->second.item.get());
                it = m_rows.erase(it);
            }
        }
        QPlatformMenuItem *before = nullptr;
        for (auto it = actions.rbegin(); it != actions.rend(); ++it) {
            const auto &action = *it;
            auto found = m_rows.find(action);
            if (found == m_rows.end()) {
                auto row = createRow(action);
                if (!row.item)
                    continue;
                m_platform->insertMenuItem(row.item.get(), before);
                found = m_rows.emplace(action, std::move(row)).first;
            }
            before = found->second.item.get();
        }
        m_platform->syncSeparatorsCollapsible(true);
    }

    std::unique_ptr<QPlatformMenu> m_platform;
    QuickMenu &m_model;
    const SingletonRegistry::Context m_context;
    std::map<QAction *, Row> m_rows;
};

std::unique_ptr<NativeMainMenu> NativeMainMenu::create(QObject &owner,
                                                       const QList<QAction *> &actions) {
    std::unique_ptr<QPlatformMenuBar> menuBar(
        QGuiApplicationPrivate::platformTheme()->createPlatformMenuBar());
    if (!menuBar)
        return {};
    return std::unique_ptr<NativeMainMenu>(new NativeMainMenu(owner, std::move(menuBar), actions));
}

NativeMainMenu::NativeMainMenu(QObject &owner, std::unique_ptr<QPlatformMenuBar> menuBar,
                               const QList<QAction *> &actions)
    : m_menuBar(std::move(menuBar)) {
    for (auto *action : actions) {
        auto *model = QuickMenu::fromAction(action);
        if (!model)
            continue;
        auto *platform = m_menuBar->createMenu();
        if (!platform)
            platform = QGuiApplicationPrivate::platformTheme()->createPlatformMenu();
        if (!platform)
            continue;
        auto menu = std::make_unique<Menu>(platform, *model, ObjectContext::of(&owner));
        m_menuBar->insertMenu(platform, nullptr);
        connect(action, &QAction::changed, menu.get(), [this, tree = menu.get()] {
            tree->refreshHeading();
            m_menuBar->syncMenu(tree->platform());
        });
        m_menus.push_back(std::move(menu));
    }
}

NativeMainMenu::~NativeMainMenu() {
    for (const auto &menu : m_menus)
        m_menuBar->removeMenu(menu->platform());
}

void NativeMainMenu::attach(QWindow *window) {
    if (!window || (window->handle() && m_menuBar->parentWindow() != window))
        m_menuBar->handleReparent(window);
}

#ifdef Q_OS_MACOS
NSMenu *NativeMainMenu::nativeMenu() const {
    const auto *menu =
        dynamic_cast<const QNativeInterface::Private::QCocoaMenuBar *>(m_menuBar.get());
    return menu ? menu->nsMenu() : nullptr;
}
#endif
