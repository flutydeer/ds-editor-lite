#include "tst_application_gui.h"
#include "../TestSupport/MainWindowFixture.h"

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

    void searchText(LogWindow &window, QQuickItem &search, const QByteArray &text) {
        QTest::mouseClick(&window, Qt::LeftButton, {}, center(search));
        QTRY_VERIFY(search.hasActiveFocus());
        QTest::keySequence(&window, QKeySequence::SelectAll);
        if (text.isEmpty())
            QTest::keyClick(&window, Qt::Key_Backspace);
        for (const auto ch : text)
            QTest::keyClick(&window, ch);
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
    for (int i = 0; i < 80; ++i)
        LogBus::instance()->append({"09:00:00", Log::Info, "LogHistory", QString::number(i)});
    LogBus::instance()->append(debug);
    LogBus::instance()->append(warning);
    LogBus::instance()->append(error);
    const auto before = runtime.documentVersion();
    const auto *beforeUndo = HistoryManager::instance()->nextUndoEntry();
    developer.showLogWindow = true;
    QVERIFY(runtime.settings().updateDeveloper({}, developer));
    QPointer<LogWindow> ownedWindow = mainWindow.window->logWindow();
    QVERIFY(ownedWindow);
    auto &window = *ownedWindow;
    window.resize(760, 360);
    window.requestActivate();
    QTRY_VERIFY(window.isExposed() && window.isActive());
    QCOMPARE(window.transientParent(), mainWindow.window->windowHandle());
    auto *view = window.rootObject();
    auto *search = view->findChild<QQuickItem *>("logSearch");
    auto *table = view->findChild<QQuickItem *>("logTableView");
    auto *clear = view->findChild<QQuickItem *>("logClear");
    auto *level = view->findChild<QQuickItem *>("logLevel");
    auto *tag = view->findChild<QQuickItem *>("logTag");
    auto *model = view->property("messages").value<QAbstractItemModel *>();
    auto *selection = view->property("selection").value<QItemSelectionModel *>();
    QVERIFY(search && table && clear && level && tag && model && selection);
    QTRY_VERIFY(table->property("topRow").toInt() > 0);
    const auto tagIndex = [&](const QString &name) {
        return view->property("tagNames").toStringList().indexOf(name);
    };
    searchText(window, *search, "fixturelog-");
    QTRY_COMPARE(model->rowCount(), 3);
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
    QTRY_VERIFY(!window.isVisible());
    mainWindow.window->activateWindow();
    QTRY_VERIFY(mainWindow.window->isActiveWindow());
    developer.showLogWindow = true;
    QVERIFY(runtime.settings().updateDeveloper({}, developer));
    QTRY_VERIFY(window.isExposed());
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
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
    QTest::wheelEvent(&window, center(*table), {0, -120});
    QVERIFY(visible(0) && visible(1));
    QTest::mouseClick(&window, Qt::LeftButton, {}, center(*cell(1)));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::ControlModifier, center(*cell(0)));
    QCOMPARE(selection->selectedRows().size(), 2);
    QTest::keySequence(&window, QKeySequence::Copy);
    QTRY_COMPARE(QApplication::clipboard()->text(),
                 error.toPlainText() + QLatin1Char('\n') + recovered.toPlainText());
    const auto position = center(*cell(1));
    QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, position, window.mapToGlobal(position));
    QCoreApplication::sendEvent(&window, &menuEvent);
    auto *menu = view->findChild<QObject *>("logContextMenu");
    auto *messagesOnly = view->findChild<QQuickItem *>("copyLogMessages");
    QVERIFY(menu && messagesOnly);
    QTRY_VERIFY(menu->property("visible").toBool() && messagesOnly->isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, {}, center(*messagesOnly));
    QTRY_COMPARE(QApplication::clipboard()->text(),
                 error.text + QLatin1Char('\n') + recovered.text);
    table->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&window, Qt::Key_Home);
    QCOMPARE(selection->selectedRows().size(), 1);
    QTest::keyClick(&window, Qt::Key_Down, Qt::ShiftModifier);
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

void ApplicationGuiTests::logViewerKeepsTheReadersPositionWhenMessagesArrive() {
    LogWindow window;
    window.resize(760, 360);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto *viewer = window.rootObject();
    auto *table = viewer->findChild<QQuickItem *>("logTableView");
    auto *follow = viewer->findChild<QQuickItem *>("logFollow");
    auto *search = viewer->findChild<QQuickItem *>("logSearch");
    auto *model = window.findChild<LogWindowModel *>();
    QVERIFY(table && follow && search && model);
    searchText(window, *search, "ReaderPosition");
    for (int row = 0; row < 65; ++row)
        model->appendMessage({"12:00:00", Log::Info, "ReaderPosition", QString::number(row)});
    QTRY_COMPARE(table->property("rows").toInt(), 65);
    QTRY_COMPARE(table->property("bottomRow").toInt(), 64);
    const auto position = center(*table);
    QTest::wheelEvent(&window, position, {0, 480});
    QTRY_VERIFY(table->property("bottomRow").toInt() < 64);
    QTRY_VERIFY(!follow->property("checked").toBool());
    const auto firstVisible = table->property("topRow").toInt();
    model->appendMessage({"12:00:01", Log::Info, "ReaderPosition", "Latest"});
    QTRY_COMPARE(table->property("rows").toInt(), 66);
    QCOMPARE(table->property("topRow").toInt(), firstVisible);
    QTest::mouseClick(&window, Qt::LeftButton, {}, center(*follow));
    QTRY_COMPARE(table->property("bottomRow").toInt(), 65);
    QVERIFY(follow->property("checked").toBool());
}
