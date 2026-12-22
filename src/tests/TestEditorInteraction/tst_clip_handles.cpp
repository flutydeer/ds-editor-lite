#include "tst_editor_interaction.h"

#include "UI/Views/TrackEditor/ClipHandleGeometry.h"

#include <QtTest/QTest>

void EditorInteractionTests::touchClipResizeFramesMatchTheNoteRing() {
    using EditorResizeUtils::HorizontalEdge;
    const QRectF modelRect(40, 10, 120, 60);
    const auto outer = ClipHandleGeometry::outerRect(modelRect);
    const auto inner = ClipHandleGeometry::innerRect(modelRect);
    QCOMPARE(inner, EditorItemGeometry::clipPaintRect(modelRect));
    QVERIFY(outer.contains(inner));
    QVERIFY(outer.left() < modelRect.left());
    QVERIFY(outer.right() > modelRect.right());
    QVERIFY(outer.top() < modelRect.top());
    QVERIFY(outer.bottom() > modelRect.bottom());

    const auto side = EditorHandleGeometry::sideBandWidth;
    const auto cap = EditorHandleGeometry::capBandWidth;
    QCOMPARE(outer, inner.adjusted(-side, -cap, side, cap));
    const auto leftBandX = (outer.left() + inner.left()) * 0.5;
    const auto rightBandX = (inner.right() + outer.right()) * 0.5;
    const auto centerY = inner.center().y();
    QVERIFY(ClipHandleGeometry::sideBandContains(modelRect, QPointF(leftBandX, centerY)));
    QVERIFY(ClipHandleGeometry::sideBandContains(modelRect, QPointF(rightBandX, centerY)));
    QVERIFY(
        ClipHandleGeometry::sideBandContains(modelRect, QPointF(modelRect.left() - 4, centerY)));
    QVERIFY(
        ClipHandleGeometry::sideBandContains(modelRect, QPointF(modelRect.right() + 4, centerY)));
    QVERIFY(!ClipHandleGeometry::sideBandContains(modelRect, QPointF(inner.center().x(), centerY)));
    QVERIFY(!ClipHandleGeometry::sideBandContains(modelRect, QPointF(outer.left() - 1, centerY)));
    QVERIFY(!ClipHandleGeometry::sideBandContains(modelRect, QPointF(outer.right() + 1, centerY)));
    QVERIFY(!ClipHandleGeometry::sideBandContains(modelRect,
                                                  QPointF(inner.center().x(), outer.top() + 0.5)));
    QVERIFY(!ClipHandleGeometry::sideBandContains(modelRect,
                                                  QPointF(inner.center().x(), outer.bottom() + 1)));

    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(QPointF(leftBandX, centerY), modelRect, 4, true),
             HorizontalEdge::Left);
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(QPointF(rightBandX, centerY), modelRect, 4, true),
             HorizontalEdge::Right);
    QCOMPARE(
        ClipHandleGeometry::resizeEdgeAt(QPointF(outer.left() - 1, centerY), modelRect, 4, true),
        HorizontalEdge::None);
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(modelRect.center(), modelRect, 4, true),
             HorizontalEdge::None);
    // Without the frame the legacy tolerance test is unchanged.
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(QPointF(leftBandX, centerY), modelRect, 4, false),
             HorizontalEdge::None);
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(QPointF(modelRect.left() + 2, centerY), modelRect, 4,
                                              false),
             HorizontalEdge::Left);
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(QPointF(modelRect.right() - 2, centerY), modelRect, 4,
                                              true),
             HorizontalEdge::Right);
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(
                 QPointF(modelRect.left() - EditorHandleGeometry::grabExpansion - 0.5, centerY),
                 modelRect, 4, true),
             HorizontalEdge::None);

    for (const auto right : {false, true}) {
        const auto grip = ClipHandleGeometry::gripRect(modelRect, right);
        QVERIFY(!grip.isEmpty());
        QVERIFY(outer.contains(grip));
        QCOMPARE(grip.center().x(), right ? rightBandX : leftBandX);
    }
    QVERIFY(ClipHandleGeometry::outerRect(QRectF()).isEmpty());
    QVERIFY(ClipHandleGeometry::gripRect(QRectF(), false).isEmpty());
}

void EditorInteractionTests::touchClipHandlesHandleNarrowClips() {
    using EditorResizeUtils::HorizontalEdge;
    const QRectF narrow(100, 10, 18, 40);
    const auto outer = ClipHandleGeometry::outerRect(narrow);
    const auto inner = ClipHandleGeometry::innerRect(narrow);
    QVERIFY(outer.left() < inner.left());
    QVERIFY(outer.right() > inner.right());
    // Both outside bands stay reachable even when the touch tolerance is wider than the clip.
    const auto leftPoint = QPointF((outer.left() + inner.left()) * 0.5, outer.center().y());
    const auto rightPoint = QPointF((inner.right() + outer.right()) * 0.5, outer.center().y());
    QVERIFY(ClipHandleGeometry::sideBandContains(narrow, leftPoint));
    QVERIFY(ClipHandleGeometry::sideBandContains(narrow, rightPoint));
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(leftPoint, narrow, 20, true), HorizontalEdge::Left);
    QCOMPARE(ClipHandleGeometry::resizeEdgeAt(rightPoint, narrow, 20, true), HorizontalEdge::Right);
    for (const auto right : {false, true}) {
        const auto grip = ClipHandleGeometry::gripRect(narrow, right);
        QVERIFY(!grip.isEmpty());
        QVERIFY(outer.contains(grip));
    }

    const QRectF scaled(40, 10, 120, 60);
    const auto scaledModel = EditorItemGeometry::scaledRect(scaled, 2.0);
    const auto scaledInner = ClipHandleGeometry::innerRect(scaledModel, 2.0);
    QCOMPARE(ClipHandleGeometry::outerRect(scaledModel, 2.0),
             scaledInner.adjusted(-EditorHandleGeometry::sideBandWidth * 2.0,
                                  -EditorHandleGeometry::capBandWidth * 2.0,
                                  EditorHandleGeometry::sideBandWidth * 2.0,
                                  EditorHandleGeometry::capBandWidth * 2.0));
    QCOMPARE(ClipHandleGeometry::outerRect(scaledModel, 2.0),
             EditorItemGeometry::scaledRect(ClipHandleGeometry::outerRect(scaled), 2.0));
}

void EditorInteractionTests::touchClipResizeFrameVisibilityRespectsSelectionAndRename() {
    QVERIFY(ClipHandleGeometry::frameVisible(true, 1, false));
    QVERIFY(!ClipHandleGeometry::frameVisible(false, 1, false));
    QVERIFY(!ClipHandleGeometry::frameVisible(true, 0, false));
    QVERIFY(!ClipHandleGeometry::frameVisible(true, 2, false));
    QVERIFY(!ClipHandleGeometry::frameVisible(true, 1, true));
}
