#include "tst_gui_components.h"

#include <lite/GUI/Controls/AdaptiveToolBarLayout.h>
#include <QtTest/QTest>

void GuiComponentTests::adaptiveToolbarSolverExactFit_data() {
    QTest::addColumn<int>("width");
    QTest::addColumn<QList<int>>("inlineItems");
    QTest::newRow("full-plus-one") << 193 << QList<int>{0, 1, 2};
    QTest::newRow("full-exact") << 192 << QList<int>{0, 1, 2};
    QTest::newRow("full-minus-one") << 191 << QList<int>{1, 2};
    QTest::newRow("second-plus-one") << 133 << QList<int>{1, 2};
    QTest::newRow("second-exact") << 132 << QList<int>{1, 2};
    QTest::newRow("second-minus-one") << 131 << QList<int>{2};
    QTest::newRow("last-plus-one") << 71 << QList<int>{2};
    QTest::newRow("last-exact") << 70 << QList<int>{2};
    QTest::newRow("last-minus-one") << 69 << QList<int>{};
    QTest::newRow("minimum-plus-one") << 51 << QList<int>{};
    QTest::newRow("minimum-exact") << 50 << QList<int>{};
}

void GuiComponentTests::adaptiveToolbarSolverExactFit() {
    QFETCH(int, width);
    QFETCH(QList<int>, inlineItems);
    using namespace AdaptiveToolBarLayout;
    const QList<Entry> entries{
        {QSize(80, 28), 0, 0, 0, true},
        {QSize(60, 28), 0, 1, 1, true},
        {QSize(40, 28), 1, 0, 2, true}
    };
    const auto plan = calculate(entries, width, QSize(20, 28), 2, 10);
    QCOMPARE(plan.fullSize, QSize(192, 28));
    QCOMPARE(plan.inlineItems, inlineItems);
    QList<int> overflowItems;
    for (int i = 0; i < entries.size(); ++i) {
        if (!inlineItems.contains(i))
            overflowItems.append(i);
        else
            QCOMPARE(plan.itemRects.at(i).size(), entries.at(i).size);
    }
    QCOMPARE(plan.overflowItems, overflowItems);
    QCOMPARE(plan.moreRects.isEmpty(), overflowItems.isEmpty());
    QCOMPARE(plan.groupRects.keys(), QList<int>({0, 1}));
    for (const int group : {0, 1}) {
        bool hasOverflow = false;
        QRect inlineRect;
        for (int i = 0; i < entries.size(); ++i) {
            if (entries.at(i).group != group)
                continue;
            if (overflowItems.contains(i))
                hasOverflow = true;
            else
                inlineRect = inlineRect.united(plan.itemRects.at(i));
        }
        QCOMPARE(plan.moreRects.contains(group), hasOverflow);
        const auto groupRect = plan.groupRects.value(group);
        QVERIFY(groupRect.left() >= 0);
        QVERIFY(groupRect.right() < width);
        if (hasOverflow) {
            const auto moreRect = plan.moreRects.value(group);
            QCOMPARE(moreRect.size(), QSize(20, 28));
            QVERIFY(groupRect.contains(moreRect));
            QCOMPARE(moreRect.right(), groupRect.right());
            if (!inlineRect.isEmpty())
                QCOMPARE(moreRect.left() - inlineRect.right() - 1, 2);
        }
    }
    QCOMPARE(plan.groupRects.value(1).left() - plan.groupRects.value(0).right() - 1, 10);
    auto inapplicable = entries;
    for (auto &entry : inapplicable)
        entry.applicable = false;
    const auto empty = calculate(inapplicable, width, QSize(20, 28), 2, 10);
    QVERIFY(empty.inlineItems.isEmpty());
    QVERIFY(empty.overflowItems.isEmpty());
    QVERIFY(empty.moreRects.isEmpty());
    QVERIFY(empty.groupRects.isEmpty());
    QCOMPARE(empty.fullSize, QSize(0, 0));

    const QMap<int, QSize> moreSizes{
        {0, QSize(20, 28)},
        {1, QSize(30, 28)}
    };
    const auto differentButtons = calculate(entries, 60, moreSizes, 2, 10);
    QVERIFY(differentButtons.inlineItems.isEmpty());
    QCOMPARE(differentButtons.moreRects.value(0).size(), QSize(20, 28));
    QCOMPARE(differentButtons.moreRects.value(1).size(), QSize(30, 28));
    QCOMPARE(differentButtons.groupRects.value(1).right(), 59);

    auto singleGroup = entries;
    singleGroup[2].applicable = false;
    const auto onlyFirstGroup = calculate(singleGroup, 20, QSize(20, 28), 2, 10);
    QVERIFY(onlyFirstGroup.inlineItems.isEmpty());
    QCOMPARE(onlyFirstGroup.moreRects.keys(), QList<int>{0});
    QCOMPARE(onlyFirstGroup.groupRects.keys(), QList<int>{0});
    QCOMPARE(onlyFirstGroup.groupRects.value(0).size(), QSize(20, 28));
}
