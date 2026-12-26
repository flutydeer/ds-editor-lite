#include "tst_application_gui.h"
#include "LyricInput.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/FillLyric/Controls/CellList.h"
#include "Modules/FillLyric/Controls/LyricCell.h"
#include "Modules/FillLyric/Controls/LyricWrapView.h"
#include "Modules/FillLyric/Utils/G2pService.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>

#include <QApplication>
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/PointerEvents.h"
#include <QCursor>
#include <QPointer>
#include <QScopeGuard>
#include <QScreen>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTimer>
#include <QWindow>
#include <QWheelEvent>
#include <QtTest/QTest>

namespace {
    // The grid resolves untagged notes through the singing context, so tests
    // need an explicit English context instead of an empty one.
    FillLyric::LyricLanguageContextPtr englishLanguageContext() {
        return std::make_shared<FillLyric::LyricLanguageContext>(
            QStringList{QStringLiteral("eng")}, QStringLiteral("eng"), QString());
    }

    using Rows = QList<QStringList>;

    Rows words(const FillLyric::LyricWrapView &grid) {
        Rows rows;
        for (const auto *line : grid.cellLists()) {
            QStringList row;
            for (const auto *cell : line->m_cells)
                row.append(cell->lyric());
            rows.append(row);
        }
        return rows;
    }

    void showGrid(FillLyric::LyricWrapView &grid, const Rows &rows) {
        QList<QList<LangNote>> notes;
        for (const auto &row : rows) {
            QList<LangNote> line;
            for (const auto &word : row)
                line.append(LangNote(word, QStringLiteral("eng"), kUnknownG2pId));
            notes.append(line);
        }
        auto *window = grid.window();
        QVERIFY(window);
        window->resize(800, 400);
        grid.setSize(QSizeF(window->size()));
        grid.init(notes);
        window->show();
        window->requestActivate();
        grid.forceActiveFocus();
        QTRY_VERIFY(window->isActive() && grid.hasActiveFocus());
        QCOMPARE(words(grid), rows);
    }

    QPoint cellPosition(FillLyric::LyricWrapView &grid, int line, int column) {
        return grid
            .mapContentToView(grid.cellLists().at(line)->m_cells.at(column)->lyricRect().center())
            .toPoint();
    }

    QPoint handlePosition(FillLyric::LyricWrapView &grid, int line) {
        return grid.mapContentToView(grid.cellLists().at(line)->handleRect().center()).toPoint();
    }

    QList<int> selectedLines(const FillLyric::LyricWrapView &grid) {
        QList<int> selected;
        for (auto *row : grid.selectedRows())
            selected.append(grid.cellLists().indexOf(row));
        return selected;
    }

    void clickAt(FillLyric::LyricWrapView &grid, const QPoint &position,
                 Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QVERIFY(grid.viewportRect().contains(position));
        QTest::mouseClick(grid.window(), Qt::LeftButton, modifiers,
                          grid.mapToScene(position).toPoint());
    }

    void chooseMenu(FillLyric::LyricWrapView &grid, const QPoint &position, const QString &text) {
        QVERIFY(grid.viewportRect().contains(position));
        auto *window = grid.window();
        QVERIFY(window);
        const auto scenePoint = grid.mapToScene(position).toPoint();
        QTest::mouseMove(window, scenePoint);
        QTest::mouseClick(window, Qt::RightButton, {}, scenePoint);
        auto *popup = grid.findChild<QObject *>(QStringLiteral("lyricGridMenu"));
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        auto *content = popup->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        // The visible menu uses a ListView. Place its entries even if the host already rendered.
        QVERIFY(QMetaObject::invokeMethod(content, "forceLayout"));
        const auto matchesCommand = [&text](QQuickItem *item) {
            return item->objectName() == QStringLiteral("quickMenuAction") &&
                   item->property("text").toString() == text;
        };
        QQuickItem *command = nullptr;
        QTRY_VERIFY2((command = TestSupport::findQuickItem(content, matchesCommand)) &&
                         command->isEnabled() && command->isVisible(),
                     qPrintable(text));
        const auto eligibleArea = [&] {
            const auto available = window->screen()->availableGeometry();
            const QRectF display(window->mapFromGlobal(available.topLeft()), available.size());
            return command->mapRectToScene(command->boundingRect())
                .intersected(content->mapRectToScene(content->boundingRect()))
                .intersected(grid.mapRectToScene(grid.boundingRect()))
                .intersected(display);
        };
        QTRY_VERIFY2(!eligibleArea().isEmpty(), qPrintable(text));
        QTest::mouseMove(window, eligibleArea().center().toPoint());
        QVERIFY2(popup->property("opened").toBool() && !eligibleArea().isEmpty(), qPrintable(text));
        const auto center = eligibleArea().center().toPoint();
        {
            QTest::mousePress(window, Qt::LeftButton, {}, center);
            const auto release = qScopeGuard([&] {
                QTest::mouseRelease(window, Qt::LeftButton, {}, center);
            });
            QVERIFY2(command->property("down").toBool(), qPrintable(text));
        }
        QTRY_VERIFY(!popup->property("visible").toBool());
    }

    QString cellMenuText(const char *text) {
        return QCoreApplication::translate("LyricCell", text);
    }
}

void ApplicationGuiTests::lyricGridSelectionDeletesOnlyChosenWords_data() {
    QTest::addColumn<QString>("selection");
    QTest::addColumn<Rows>("expected");
    QTest::addColumn<bool>("menu");
    QTest::newRow("single-word") << QStringLiteral("single")
                                 << Rows{
                                        {"one", "three"},
                                        {"four", "five"},
                                        {"six"}
    } << false;
    QTest::newRow("shift-across-lines")
        << QStringLiteral("shift") << Rows{{"one"}, {"five"}, {"six"}} << false;
    QTest::newRow("reverse-drag") << QStringLiteral("drag") << Rows{{"one"}, {"five"}, {"six"}}
                                  << false;
    QTest::newRow("wrapped-reverse-drag")
        << QStringLiteral("wrapped-drag") << Rows{{"one"}, {"five"}, {"six"}} << false;
    QTest::newRow("whole-line") << QStringLiteral("line")
                                << Rows{
                                       {"four", "five"},
                                       {"six"}
    } << false;
    QTest::newRow("last-word-in-line") << QStringLiteral("last")
                                       << Rows{
                                              {"one", "two", "three"},
                                              {"four", "five"}
    } << false;
    QTest::newRow("nonadjacent-lines-context-menu")
        << QStringLiteral("lines") << Rows{{"four", "five"}} << true;
}

void ApplicationGuiTests::lyricGridSelectionDeletesOnlyChosenWords() {
    QFETCH(QString, selection);
    QFETCH(Rows, expected);
    QFETCH(bool, menu);
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    const auto before = context->m_coreRuntime->documentVersion();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    FillLyric::G2pService g2p(singingClip->singerIdentifier(),
                              SynthrtEngine::instance().languageService());
    QQuickWindow window;
    FillLyric::LyricWrapView grid({}, englishLanguageContext(), &g2p, window.contentItem());
    showGrid(grid, {
                       {"one", "two", "three"},
                       {"four", "five"},
                       {"six"}
    });
    if (QTest::currentTestFailed())
        return;
    if (selection == QStringLiteral("wrapped-drag")) {
        window.resize(120, 600);
        grid.setSize(QSizeF(window.size()));
        QTRY_VERIFY(cellPosition(grid, 0, 2).y() > cellPosition(grid, 0, 0).y());
    }
    QSignalSpy countChanged(&grid, &FillLyric::LyricWrapView::noteCountChanged);
    if (selection == QStringLiteral("line")) {
        clickAt(grid, handlePosition(grid, 0));
    } else if (selection == QStringLiteral("lines")) {
        clickAt(grid, handlePosition(grid, 0));
        clickAt(grid, handlePosition(grid, 2), Qt::ControlModifier);
        QCOMPARE(selectedLines(grid), (QList<int>{0, 2}));
    } else if (selection == QStringLiteral("last")) {
        clickAt(grid, cellPosition(grid, 2, 0));
    } else if (selection == QStringLiteral("drag") || selection == QStringLiteral("wrapped-drag")) {
        const auto start = grid.mapToScene(cellPosition(grid, 1, 0)).toPoint();
        const auto finish = grid.mapToScene(cellPosition(grid, 0, 1)).toPoint();
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(&window, finish);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, finish);
    } else {
        clickAt(grid, cellPosition(grid, 0, 1));
        if (selection == QStringLiteral("shift"))
            clickAt(grid, cellPosition(grid, 1, 0), Qt::ShiftModifier);
    }
    if (QTest::currentTestFailed())
        return;
    if (menu)
        chooseMenu(grid, handlePosition(grid, 0), FillLyric::LyricWrapView::tr("delete lines"));
    else
        QTest::keyClick(&window, Qt::Key_Delete);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), expected);
    if (menu) {
        QVERIFY(selectedLines(grid).isEmpty());
        clickAt(grid, cellPosition(grid, 0, 1));
        if (QTest::currentTestFailed())
            return;
        QVERIFY(grid.cellLists().first()->m_cells.at(1)->isSelected());
    }
    int count = 0;
    for (const auto &row : expected)
        count += row.size();
    QTRY_VERIFY(!countChanged.isEmpty());
    QTRY_COMPARE(countChanged.last().first().toInt(), count);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::lyricGridMovesSelectedLinesTogether_data() {
    QTest::addColumn<bool>("menu");
    QTest::newRow("keyboard") << false;
    QTest::newRow("context-menu") << true;
}

void ApplicationGuiTests::lyricGridMovesSelectedLinesTogether() {
    QFETCH(bool, menu);
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    FillLyric::G2pService g2p(singingClip->singerIdentifier(),
                              SynthrtEngine::instance().languageService());
    QQuickWindow window;
    FillLyric::LyricWrapView grid({}, englishLanguageContext(), &g2p, window.contentItem());
    const Rows original{{"one"}, {"two"}, {"three"}, {"four"}};
    showGrid(grid, original);
    if (QTest::currentTestFailed())
        return;
    clickAt(grid, handlePosition(grid, 2));
    QCOMPARE(selectedLines(grid), QList<int>{2});
    clickAt(grid, handlePosition(grid, 1), Qt::ControlModifier);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(selectedLines(grid), (QList<int>{1, 2}));
    auto *firstSelected = grid.cellLists().at(1);
    auto *secondSelected = grid.cellLists().at(2);
    const auto move = [&](bool up) {
        if (menu)
            chooseMenu(grid, handlePosition(grid, grid.cellLists().indexOf(firstSelected)),
                       FillLyric::LyricWrapView::tr(up ? "move up" : "move down"));
        else
            QTest::keyClick(&window, up ? Qt::Key_Up : Qt::Key_Down);
    };
    move(true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{{"two"}, {"three"}, {"one"}, {"four"}}));
    for (int index = 1; index < grid.cellLists().size(); ++index)
        QVERIFY(grid.cellLists().at(index - 1)->y() < grid.cellLists().at(index)->y());
    QCOMPARE(grid.cellLists().first(), firstSelected);
    QCOMPARE(grid.cellLists().at(1), secondSelected);
    move(false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), original);
    for (int index = 1; index < grid.cellLists().size(); ++index)
        QVERIFY(grid.cellLists().at(index - 1)->y() < grid.cellLists().at(index)->y());
    if (menu) {
        const auto blankPosition = [&] {
            const auto textRight = firstSelected->m_cells.last()->bounds().right();
            return grid
                .mapContentToView(QPointF(textRight + 16, firstSelected->bounds().center().y()))
                .toPoint();
        };
        const auto chooseRowMenu = [&](const QString &text) {
            const auto belowRows =
                grid.mapContentToView(QPointF(16, grid.cellLists().last()->bounds().bottom() + 20))
                    .toPoint();
            clickAt(grid, belowRows);
            QVERIFY(grid.selectedCells().isEmpty() && grid.selectedRows().isEmpty());
            chooseMenu(grid, blankPosition(), text);
        };
        chooseRowMenu(FillLyric::CellList::tr("move down"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(words(grid), (Rows{{"one"}, {"three"}, {"two"}, {"four"}}));
        QCOMPARE(grid.cellLists().at(2), firstSelected);
        chooseRowMenu(FillLyric::CellList::tr("move up"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(words(grid), original);
        QCOMPARE(grid.cellLists().at(1), firstSelected);
        chooseRowMenu(FillLyric::CellList::tr("delete line"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(words(grid), (Rows{{"one"}, {"three"}, {"four"}}));
        QCOMPARE(grid.cellLists().at(1), secondSelected);
    }
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::lyricGridSplitKeepsTheNewLineEditable() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    FillLyric::G2pService g2p(singingClip->singerIdentifier(),
                              SynthrtEngine::instance().languageService());
    QQuickWindow window;
    FillLyric::LyricWrapView grid({}, englishLanguageContext(), &g2p, window.contentItem());
    showGrid(grid, {
                       {"one", "two", "three"}
    });
    if (QTest::currentTestFailed())
        return;
    chooseMenu(grid, cellPosition(grid, 0, 1), cellMenuText("linebreak"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{
                              {"one"},
                              {"two", "three"}
    }));
    const auto editPosition = cellPosition(grid, 1, 0);
    clickAt(grid, editPosition);
    QTest::keyClick(&window, Qt::Key_F2);
    QQuickItem *word = nullptr;
    QTRY_VERIFY((word = LyricInput::item(&grid, QStringLiteral("lyricCellText"))) &&
                word->hasActiveFocus());
    LyricInput::paste(&grid, word, QStringLiteral("replacement"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!word->isVisible());
    auto *cell = grid.cellLists().at(1)->m_cells.first();
    QCOMPARE(cell->lyric(), QStringLiteral("two"));

    for (const bool accept : {false, true}) {
        chooseMenu(grid, editPosition, cellMenuText("Custom Syllables"));
        if (QTest::currentTestFailed())
            return;
        QPointer<QQuickWindow> prompt;
        QTRY_VERIFY((prompt = window.findChild<QQuickWindow *>("lyricSyllablePrompt")) &&
                    prompt->isActive() && prompt->activeFocusItem());
        QCOMPARE(prompt->transientParent(), &window);
        LyricInput::paste(prompt->contentItem(), prompt->activeFocusItem(), QStringLiteral("t uw"));
        if (QTest::currentTestFailed())
            return;
        QTest::keyClick(prompt, accept ? Qt::Key_Return : Qt::Key_Escape);
        QTRY_VERIFY(!prompt && window.isActive());
        QTRY_COMPARE(cell->note()->revised, accept);
    }
    QCOMPARE(cell->note()->syllableRevised, QStringLiteral("t uw"));
    clickAt(grid, cellPosition(grid, 1, 0));
    chooseMenu(grid, cellPosition(grid, 1, 0), cellMenuText("delete cell"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{{"one"}, {"three"}}));
    clickAt(grid, cellPosition(grid, 0, 0));
    QTest::keyClick(&window, Qt::Key_Delete);
    QCOMPARE(words(grid), (Rows{{"three"}}));
    chooseMenu(grid, cellPosition(grid, 0, 0), cellMenuText("add next cell"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{
                              {"three", ""}
    }));
    chooseMenu(grid, cellPosition(grid, 0, 1), cellMenuText("delete cell"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{{"three"}}));
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::lyricGridMenusInsertAndClearWords() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    // Use the same short hold threshold for both devices.
    auto *hints = QGuiApplication::styleHints();
    const auto holdInterval = hints->mousePressAndHoldInterval();
    const auto restore = qScopeGuard([&] { hints->setMousePressAndHoldInterval(holdInterval); });
    hints->setMousePressAndHoldInterval(60);
    FillLyric::G2pService g2p(singingClip->singerIdentifier(),
                              SynthrtEngine::instance().languageService());
    QQuickWindow window;
    FillLyric::LyricWrapView grid({}, englishLanguageContext(), &g2p, window.contentItem());
    showGrid(grid, {
                       {"one", "two"},
                       {"three"}
    });
    if (QTest::currentTestFailed())
        return;
    auto *menu = grid.findChild<QObject *>(QStringLiteral("lyricGridMenu"));
    QVERIFY(menu);
    const auto point = grid.mapToScene(cellPosition(grid, 0, 1)).toPoint();
    QSignalSpy opening(menu, SIGNAL(aboutToShow()));
    QTest::mousePress(&window, Qt::LeftButton, {}, point);
    opening.wait(2 * hints->mousePressAndHoldInterval());
    QTest::mouseRelease(&window, Qt::LeftButton, {}, point);
    QVERIFY2(opening.isEmpty(), "Holding the mouse button must not open a menu");

    auto touch = QTest::touchEvent(&window, QTest::createTouchDevice(), false);
    touch.press(0, point).commit();
    const bool opened = QTest::qWaitFor([&] { return menu->property("opened").toBool(); });
    touch.release(0, point).commit();
    QVERIFY(opened && menu->property("visible").toBool());
    QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("visible").toBool());
    chooseMenu(grid, cellPosition(grid, 0, 1), cellMenuText("add prev cell"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{
                              {"one", "", "two"},
                              {"three"}
    }));
    clickAt(grid, cellPosition(grid, 0, 0));
    clickAt(grid, cellPosition(grid, 0, 2), Qt::ControlModifier);
    chooseMenu(grid, cellPosition(grid, 0, 0), FillLyric::LyricWrapView::tr("clear cells"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{
                              {"", "", ""},
                              {"three"}
    }));
    clickAt(grid, handlePosition(grid, 1));
    chooseMenu(grid, handlePosition(grid, 1), FillLyric::CellList::tr("add prev line"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{
                              {"", "", ""},
                              {""},
                              {"three"}
    }));
    clickAt(grid, handlePosition(grid, 2));
    chooseMenu(grid, handlePosition(grid, 2), FillLyric::CellList::tr("add next line"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{
                              {"", "", ""},
                              {""},
                              {"three"},
                              {""}
    }));
    clickAt(grid, handlePosition(grid, 3));
    chooseMenu(grid, handlePosition(grid, 3), FillLyric::CellList::tr("append cell"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(words(grid), (Rows{
                              {"", "", ""},
                              {""},
                              {"three"},
                              {"", ""}
    }));
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::lyricGridZoomAndScrollKeepWordsSelectable() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    const auto before = context->m_coreRuntime->documentVersion();
    FillLyric::G2pService g2p(singingClip->singerIdentifier(),
                              SynthrtEngine::instance().languageService());
    QQuickWindow window;
    FillLyric::LyricWrapView grid({}, englishLanguageContext(), &g2p, window.contentItem());
    auto font = grid.font();
    font.setPointSizeF(12);
    grid.setFont(font);
    Rows original;
    for (int row = 0; row < 20; ++row)
        original.append({QString::number(row), QStringLiteral("word")});
    showGrid(grid, original);
    if (QTest::currentTestFailed())
        return;
    auto *first = grid.cellLists().first()->m_cells.first();
    clickAt(grid, cellPosition(grid, 0, 0));
    QVERIFY(first->isSelected());
    const auto originalRect = first->lyricRect();
    QSignalSpy zoomed(&grid, &FillLyric::LyricWrapView::fontSizeChanged);
    const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
        const auto position = grid.viewportRect().center().toPoint();
        QWheelEvent event(grid.mapToScene(position), grid.mapToGlobal(position), {}, {0, delta},
                          Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&window, &event);
    };
    wheel(240, Qt::ControlModifier);
    QCOMPARE(grid.font().pointSizeF(), 14);
    QCOMPARE(zoomed.size(), 1);
    QVERIFY(first->lyricRect().height() > originalRect.height());
    QVERIFY(first->isSelected());
    QCOMPARE(words(grid), original);
    QTRY_VERIFY(grid.contentHeight() > grid.viewportRect().height());
    wheel(-120, Qt::NoModifier);
    QTRY_VERIFY(grid.scrollOffset() > 0);
    QCOMPARE(grid.font().pointSizeF(), 14);
    QCOMPARE(zoomed.size(), 1);
    grid.ensureVisible(first);
    QTRY_VERIFY(grid.viewportRect().contains(cellPosition(grid, 0, 1)));
    clickAt(grid, cellPosition(grid, 0, 1));
    QTest::keyClick(&window, Qt::Key_Delete);
    original.first().removeLast();
    QCOMPARE(words(grid), original);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::lyricGridPanningKeepsTheSelection() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    FillLyric::G2pService g2p(singingClip->singerIdentifier(),
                              SynthrtEngine::instance().languageService());
    QQuickWindow window;
    FillLyric::LyricWrapView grid({}, englishLanguageContext(), &g2p, window.contentItem());
    Rows rows;
    for (int row = 0; row < 20; ++row)
        rows.append({QString::number(row), QStringLiteral("word")});
    showGrid(grid, rows);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(grid.contentHeight() > grid.viewportRect().height());
    const auto first = cellPosition(grid, 0, 0);
    clickAt(grid, first);
    const auto selected = grid.selectedCells();
    QVERIFY(!selected.isEmpty());
    const auto start = grid.mapToScene(grid.viewportRect().center()).toPoint();
    const auto end = start + QPoint(0, 100);
    const auto verifyPull = [&] {
        QVERIFY(cellPosition(grid, 0, 0).y() > first.y());
        QCOMPARE(grid.scrollOffset(), 0.);
    };
    const auto verifyReturn = [&] {
        QTRY_COMPARE(cellPosition(grid, 0, 0), first);
        QCOMPARE(grid.selectedCells(), selected);
    };
    auto *screen = QTest::createTouchDevice();
    {
        auto touch = QTest::touchEvent(&window, screen, false);
        touch.press(0, start).commit();
        const auto release = qScopeGuard([&] { touch.release(0, end).commit(); });
        QVERIFY(TestSupport::moveTouchAcrossFrames(window, touch, 0, start, end));
        verifyPull();
    }
    verifyReturn();

    const QPointingDevice pen("pen", 3, QInputDevice::DeviceType::Stylus,
                              QPointingDevice::PointerType::Pen, QInputDevice::Capability::Position,
                              1, 1);
    quint64 timestamp = 100;
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletPress, start, .8, Qt::LeftButton,
                                 Qt::LeftButton, timestamp);
    for (int step = 1; step <= 5; ++step)
        TestSupport::sendTabletEvent(window, pen, QEvent::TabletMove,
                                     start + (end - start) * step / 5, .8, Qt::NoButton,
                                     Qt::LeftButton, timestamp += 16);
    verifyPull();
    TestSupport::sendTabletEvent(window, pen, QEvent::TabletRelease, end, 0, Qt::LeftButton,
                                 Qt::NoButton, timestamp += 16);
    verifyReturn();

    auto *pad = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad);
    const auto pan = [&](Qt::ScrollPhase phase, int pixels) {
        QWheelEvent event(start, window.mapToGlobal(start), {0, pixels}, {0, pixels * 2},
                          Qt::NoButton, Qt::NoModifier, phase, false, Qt::MouseEventNotSynthesized,
                          pad);
        QApplication::sendEvent(&window, &event);
    };
    pan(Qt::ScrollBegin, 60);
    verifyPull();
    pan(Qt::ScrollEnd, 0);
    verifyReturn();
    const auto other = grid.mapToScene(cellPosition(grid, 0, 1)).toPoint();
    auto tap = QTest::touchEvent(&window, screen, false);
    tap.press(0, other).commit();
    tap.release(0, other).commit();
    QVERIFY(grid.cellLists().first()->m_cells.at(1)->isSelected());
    QVERIFY(!grid.cellLists().first()->m_cells.first()->isSelected());
}
