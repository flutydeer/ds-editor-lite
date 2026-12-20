#include "MainWindowInputs.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/QuickTrackSidebar.h"

#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Window/MainWindow.h"
#include "UI/Utils/QuickMenu.h"

#include <QAction>
#include <QQuickItem>
#include "../TestSupport/MainMenuControls.h"
#include <QtTest/QTest>

namespace TestSupport {
    void activateMainMenuAction(MainWindow &window, const char *text, const char *submenu,
                                MenuInput input) {
        auto *bar = window.menuView();
        QVERIFY(bar);
        QuickMenu *owner = nullptr;
        QuickMenu *parentMenu = nullptr;
        QAction *choice = nullptr;
        for (auto *menuAction : bar->actions()) {
            if (auto *menu = QuickMenu::fromAction(menuAction)) {
                auto *actionsMenu = menu;
                if (submenu) {
                    actionsMenu = nullptr;
                    for (auto *action : menu->actions()) {
                        if (QuickMenu::fromAction(action) &&
                            action->text() ==
                                QCoreApplication::translate("MainMenuViewPrivate", submenu))
                            actionsMenu = QuickMenu::fromAction(action);
                    }
                    if (!actionsMenu)
                        continue;
                }
                for (auto *action : actionsMenu->actions()) {
                    if (action->text() ==
                        QCoreApplication::translate("MainMenuViewPrivate", text)) {
                        owner = actionsMenu;
                        parentMenu = menu;
                        choice = action;
                    }
                }
            }
        }
        QVERIFY(owner);
        QVERIFY(choice);
        QVERIFY(choice->isEnabled());
        if (input == MenuInput::Action) {
            choice->trigger();
            return;
        }
        openMainMenu(*bar, *parentMenu);
        if (QTest::currentTestFailed())
            return;
        if (parentMenu != owner)
            clickMenuRow(*bar, *parentMenu, *owner->menuAction());
        if (!QTest::currentTestFailed())
            clickMenuRow(*bar, *owner, *choice);
    }

    QQuickItem *trackNameLabel(TrackListView *trackList) {
        auto *label = TestSupport::sidebarControl(trackList, 0, QStringLiteral("leTrackName"));
        return label && label->isVisible() ? label : nullptr;
    }

    void replaceInlineText(QQuickItem *target, QPoint position, const QString &text) {
        auto *surface = target->window();
        QVERIFY(surface && QRect(QPoint{}, surface->size()).contains(position));
        QTest::mouseDClick(surface, Qt::LeftButton, {}, position);
        QTest::mouseRelease(surface, Qt::LeftButton, {}, position);
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = TestSupport::ClipBar::field(target)) && field->hasActiveFocus());
        QTest::keySequence(surface, QKeySequence::SelectAll);
        TestSupport::ClipBar::type(field, text);
    }

    void typeTrackName(MainWindow &window, const QString &text) {
        auto *trackList = window.tracks()->trackList();
        QVERIFY(trackList);
        QQuickItem *label = nullptr;
        QTRY_VERIFY((label = trackNameLabel(trackList)));
        replaceInlineText(label, TestSupport::quickCenter(label), text);
    }
}
