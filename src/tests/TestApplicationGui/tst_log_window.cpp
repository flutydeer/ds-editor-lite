#include "tst_application_gui.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/QuickItems.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Window/LogWindow.h"
#include <lite/History/HistoryManager.h>
#include <lite/Support/LogBus.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QItemSelectionModel>
#include <QQuickItem>
#include <QScopeGuard>
#include <QTouchEvent>
#include <QtTest/qtestwheel.h>
#include <QtTest>
#include <thread>

namespace {
    QPoint center(const QQuickItem &item) {
        return item.mapToScene(item.boundingRect().center()).toPoint();
    }

    void selectComboEntry(LogWindow &window, QQuickItem &combo, int index) {
        QVERIFY(index >= 0);
        combo.forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(&window, Qt::Key_Home);
        for (int row = 0; row < index; ++row)
            QTest::keyClick(&window, Qt::Key_Down);
        QCOMPARE(combo.property("currentIndex").toInt(), index);
    }

    void searchText(LogWindow &window, QQuickItem &search, const QString &text) {
        QTest::mouseClick(&window, Qt::LeftButton, {}, center(search));
        QVERIFY(search.hasActiveFocus());
        QTest::keySequence(&window, QKeySequence::SelectAll);
        if (text.isEmpty()) {
            QTest::keyClick(&window, Qt::Key_Backspace);
        } else {
            QApplication::clipboard()->setText(text);
            QTest::keySequence(&window, QKeySequence::Paste);
        }
        QCOMPARE(search.property("text").toString(), text);
    }

    void exerciseTagPicker(LogWindow &window, QQuickItem &tag) {
        const auto initial = tag.property("currentIndex").toInt();
        QSignalSpy accepted(&tag, SIGNAL(activated(int)));
        QTest::wheelEvent(&window, center(tag), {0, -120});
        QCOMPARE(tag.property("currentIndex").toInt(), initial);
        QVERIFY(accepted.isEmpty());

        auto *popup = tag.property("popup").value<QObject *>();
        QVERIFY(popup);
        QTest::mouseClick(&window, Qt::LeftButton, {}, center(tag));
        QTRY_VERIFY(popup->property("opened").toBool());
        auto *list = popup->property("contentItem").value<QQuickItem *>();
        QVERIFY(list);
        QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
        const auto from = list->mapToScene({list->width() / 2, list->height() * 0.8}).toPoint();
        const auto to = list->mapToScene({list->width() / 2, list->height() * 0.2}).toPoint();
        const auto start = list->property("contentY").toReal();
        auto *device = QTest::createTouchDevice();
        auto *host = list->window();
        QVERIFY(host);
        auto touch = QTest::touchEvent(host, device, false);
        touch.press(0, from).commit();
        const bool moved = TestSupport::moveTouchAcrossFrames(*host, touch, 0, from, to);
        const auto afterDrag = list->property("contentY").toReal();
        touch.release(0, to).commit();
        QVERIFY(moved);
        QVERIFY(afterDrag > start);
        QTRY_VERIFY(!list->property("moving").toBool());
        QVERIFY(popup->property("opened").toBool());
        QCOMPARE(tag.property("currentIndex").toInt(), initial);
        QVERIFY(accepted.isEmpty());

        auto *contents = list->property("contentItem").value<QQuickItem *>();
        QVERIFY(contents);
        const auto position = list->mapToItem(contents, list->boundingRect().center());
        int row = -1;
        QVERIFY(QMetaObject::invokeMethod(list, "indexAt", qReturnArg(row), position.x(),
                                          position.y()));
        const auto tags = window.tagNames();
        QVERIFY(row > initial && row < tags.size());
        const auto selectedTag = tags.at(row);
        const auto tap = center(*list);
        touch.press(0, tap).commit();
        QTouchEvent cancel(QEvent::TouchCancel, device);
        QCoreApplication::sendEvent(host, &cancel);
        QVERIFY(popup->property("opened").toBool());
        QVERIFY(accepted.isEmpty());

        touch.press(0, tap).commit();
        touch.release(0, tap).commit();
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(tag.property("currentText").toString(), selectedTag);
        QCOMPARE(accepted.size(), 1);

        QTest::mouseClick(&window, Qt::LeftButton, {}, center(tag));
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(&window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(tag.property("currentText").toString(), selectedTag);
        QCOMPARE(accepted.size(), 1);
        selectComboEntry(window, tag, initial);
    }
}

void ApplicationGuiTests::logWindowFiltersLiveMessagesAndCopiesDisplayedOrder() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restoreSettings = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateDeveloper({}, settings.get().developer)); });
    auto developer = settings.get().developer;
    developer.showLogWindow = false;
    QVERIFY(runtime.settings().updateDeveloper({}, developer));
    TestSupport::MainWindowFixture mainWindow;
    mainWindow.show();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!mainWindow.window->logWindow());
    const QString firstTag = QStringLiteral("FixtureLog-A");
    const QString secondTag = QStringLiteral("FixtureLog-B");
    const Log::LogMessage debug("10:00:00", Log::Debug, firstTag, "Inspect source");
    const Log::LogMessage warning("10:00:01", Log::Warning, firstTag, "Missing source");
    const Log::LogMessage error("10:00:02", Log::Error, secondTag, "Output failed");
    const Log::LogMessage recovered("10:00:03", Log::Warning, secondTag, "Output recovered");
    for (int i = 0; i < 48; ++i)
        LogBus::instance()->append({"08:59:00", Log::Info,
                                    QStringLiteral("Tag picker %1").arg(i, 2, 10, u'0'), "Choice"});
    for (int i = 0; i < 80; ++i)
        LogBus::instance()->append({"09:00:00", Log::Info, "LogHistory", QString::number(i)});
    LogBus::instance()->append(debug);
    LogBus::instance()->append(warning);
    LogBus::instance()->append(error);
    const auto before = runtime.documentVersion();
    const auto *beforeUndo = HistoryManager::instance()->nextUndoEntry();
    {
        AppOptionsDialog panel;
        TestSupport::openOptionsPage(panel, AppOptionsGlobal::DeveloperOptions);
        if (QTest::currentTestFailed())
            return;
        auto *toggle = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("developerLogWindow"));
        QVERIFY(toggle && !toggle->property("checked").toBool());
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        TestSupport::clickSetting(panel, toggle);
        QVERIFY(!toggle->property("checked").toBool());
        QVERIFY(!appOptions->developer()->showLogWindow);
        auto *log = mainWindow.window->logWindow();
        QVERIFY(!log || !log->isVisible());
        QVERIFY(writeFailure.restore());
        TestSupport::clickSetting(panel, toggle);
        QVERIFY(toggle->property("checked").toBool());
        QVERIFY(AppOptions().developer()->showLogWindow);
    }
    developer.showLogWindow = true;
    QPointer<LogWindow> ownedWindow = mainWindow.window->logWindow();
    QVERIFY(ownedWindow);
    auto &window = *ownedWindow;
    window.resize(760, 360);
    window.requestActivate();
    QTRY_VERIFY(window.isExposed() && window.isActive());
    QCOMPARE(window.transientParent(), mainWindow.window.get());
    auto *view = window.rootObject();
    auto *search = view->findChild<QQuickItem *>("logSearch");
    auto *table = view->findChild<QQuickItem *>("logTableView");
    auto *follow = view->findChild<QQuickItem *>("logFollow");
    auto *clear = view->findChild<QQuickItem *>("logClear");
    auto *level = view->findChild<QQuickItem *>("logLevel");
    auto *tag = view->findChild<QQuickItem *>("logTag");
    auto *model = window.messages();
    auto *selection = window.selection();
    QVERIFY(search && table && follow && clear && level && tag && model && selection);
    QTRY_COMPARE(table->property("bottomRow").toInt(), model->rowCount() - 1);
    exerciseTagPicker(window, *tag);
    if (QTest::currentTestFailed())
        return;
    searchText(window, *search, "LogHistory");
    QCOMPARE(model->rowCount(), 80);
    QTRY_COMPARE(table->property("bottomRow").toInt(), 79);
    QTest::wheelEvent(&window, center(*table), {0, 480});
    QTRY_VERIFY(table->property("bottomRow").toInt() < 79);
    QVERIFY(!follow->property("checked").toBool());
    const auto firstVisible = table->property("topRow").toInt();
    LogBus::instance()->append({"09:00:01", Log::Info, "LogHistory", "Latest"});
    QTRY_COMPARE(model->rowCount(), 81);
    QCOMPARE(table->property("topRow").toInt(), firstVisible);
    QTest::mouseClick(&window, Qt::LeftButton, {}, center(*follow));
    QTRY_COMPARE(table->property("bottomRow").toInt(), 80);
    QVERIFY(follow->property("checked").toBool());

    QTest::mouseClick(&window, Qt::LeftButton, {}, center(*search));
    QTest::keySequence(&window, QKeySequence::SelectAll);
    QApplication::clipboard()->clear();
    TestSupport::clickTextEditAction(
        *search, QCoreApplication::translate("QLineEdit", "&Copy").remove(u'&'));
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("LogHistory"));
    QTRY_VERIFY(search->hasActiveFocus());
    QTest::keySequence(&window, QKeySequence::SelectAll);
    QApplication::clipboard()->setText(QStringLiteral("fixturelog-"));
    TestSupport::clickTextEditAction(
        *search, QCoreApplication::translate("QLineEdit", "&Paste").remove(u'&'));
    QCOMPARE(model->rowCount(), 3);
    TestSupport::clickTextEditAction(
        *search, QCoreApplication::translate("QLineEdit", "&Undo").remove(u'&'));
    QCOMPARE(model->rowCount(), 81);

    const auto tagIndex = [&](const QString &name) {
        return window.tagNames().indexOf(name);
    };
    searchText(window, *search, "fixturelog-");
    QCOMPARE(model->rowCount(), 3);
    std::thread producer([&] { LogBus::instance()->append(recovered); });
    producer.join();
    QTRY_COMPARE(model->rowCount(), 4);

    selectComboEntry(window, *level, Log::Warning);
    QCOMPARE(model->rowCount(), 3);
    selectComboEntry(window, *tag, tagIndex(firstTag));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, LogWindowModel::TextColumn).data().toString(), warning.text);
    const Log::LogMessage late("10:00:04", Log::Warning, "FixtureLog-0", "New worker connected");
    LogBus::instance()->append(late);
    QTRY_VERIFY(tagIndex(late.tag) >= 0);
    QVERIFY(tagIndex(late.tag) < tagIndex(firstTag));
    QCOMPARE(tag->property("currentText").toString(), firstTag);
    QCOMPARE(model->rowCount(), 1);
    selectComboEntry(window, *tag, tagIndex(late.tag));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, LogWindowModel::TextColumn).data().toString(), late.text);
    selectComboEntry(window, *tag, tagIndex(firstTag));
    searchText(window, *search, "OUTPUT");
    QCOMPARE(model->rowCount(), 0);
    selectComboEntry(window, *tag, tagIndex(secondTag));
    QCOMPARE(model->rowCount(), 2);

    developer.showLogWindow = false;
    QVERIFY(runtime.settings().updateDeveloper({}, developer));
    QVERIFY(ownedWindow && !window.isVisible());
    mainWindow.window->requestActivate();
    QTRY_VERIFY(mainWindow.window->isActive());
    developer.showLogWindow = true;
    QVERIFY(runtime.settings().updateDeveloper({}, developer));
    window.requestActivate();
    QTRY_VERIFY(window.isExposed() && window.isActive());
    QCOMPARE(mainWindow.window->logWindow(), ownedWindow.data());
    QCOMPARE(search->property("text").toString(), QStringLiteral("OUTPUT"));
    QCOMPARE(tag->property("currentText").toString(), secondTag);
    QCOMPARE(model->rowCount(), 2);
    AppOptions persisted;
    QVERIFY(persisted.developer()->showLogWindow);

    const auto cell = [&](int row) {
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(table, "itemAtIndex", qReturnArg(item),
                                  model->index(row, LogWindowModel::TextColumn));
        return item;
    };
    const auto visible = [&](int row) {
        const auto *item = cell(row);
        return item && table->contains(table->mapFromScene(center(*item)));
    };
    const auto viewPosition = [&] {
        return QStringLiteral("Rows %1-%2, columns %3-%4, viewport %5 × %6 at (%7, %8)")
            .arg(table->property("topRow").toInt())
            .arg(table->property("bottomRow").toInt())
            .arg(table->property("leftColumn").toInt())
            .arg(table->property("rightColumn").toInt())
            .arg(table->width())
            .arg(table->height())
            .arg(table->property("contentX").toReal())
            .arg(table->property("contentY").toReal());
    };
    QTRY_VERIFY2(visible(0) && visible(1), qPrintable(viewPosition()));
    const auto originalWidth = table->width();
    window.resize(window.width() - 100, window.height() + 80);
    QTRY_VERIFY(table->width() < originalWidth);
    QTRY_VERIFY2(visible(0) && visible(1), qPrintable(viewPosition()));
    QTest::wheelEvent(&window, center(*table), {0, -120});
    QVERIFY(visible(0) && visible(1));
    QTest::mouseClick(&window, Qt::LeftButton, {}, center(*cell(1)));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::ControlModifier, center(*cell(0)));
    QCOMPARE(selection->selectedRows().size(), 2);
    QVERIFY(table->hasActiveFocus());
    const auto blank = table->mapToScene({table->width() / 2, table->height() - 12}).toPoint();
    QTest::mouseClick(&window, Qt::LeftButton, {}, blank);
    QTRY_VERIFY(!table->hasActiveFocus());
    QCOMPARE(selection->selectedRows().size(), 2);
    QTest::keySequence(&window, QKeySequence::Copy);
    QCOMPARE(QApplication::clipboard()->text(),
             error.toPlainText() + QLatin1Char('\n') + recovered.toPlainText());
    const auto position = center(*cell(1));
    QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, position, window.mapToGlobal(position));
    QCoreApplication::sendEvent(&window, &menuEvent);
    auto *menu = view->findChild<QObject *>("logContextMenu");
    auto *messagesOnly = view->findChild<QQuickItem *>("copyLogMessages");
    QVERIFY(menu && messagesOnly);
    QTRY_VERIFY(menu->property("visible").toBool() && messagesOnly->isVisible());
    TestSupport::clickPopupControl(messagesOnly);
    QCOMPARE(QApplication::clipboard()->text(), error.text + QLatin1Char('\n') + recovered.text);
    window.requestActivate();
    table->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(table->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Home);
    QCOMPARE(selection->selectedRows().size(), 1);
    QTest::keyClick(&window, Qt::Key_Down, Qt::ShiftModifier);
    QCOMPARE(selection->selectedRows().size(), 2);
    QTest::keyClick(&window, Qt::Key_Home, Qt::ControlModifier);
    QCOMPARE(selection->currentIndex().row(), 0);
    QCOMPARE(selection->selectedRows().size(), 2);
    QTest::keyClick(&window, Qt::Key_Home);
    QTest::keySequence(&window, QKeySequence::SelectAll);
    QCOMPARE(selection->selectedRows().size(), 2);
    QTest::mouseClick(&window, Qt::LeftButton, {}, center(*clear));
    QCOMPARE(model->rowCount(), 0);
    searchText(window, *search, {});
    QCOMPARE(model->rowCount(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(HistoryManager::instance()->nextUndoEntry(), beforeUndo);
    window.close();
    QVERIFY(runtime.settings().getSettings().get().developer.showLogWindow);
}
