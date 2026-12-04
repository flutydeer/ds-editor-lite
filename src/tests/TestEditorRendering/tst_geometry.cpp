#include "tst_editor_rendering.h"

#include <QtTest/QTest>
#include "UI/Views/Common/AudioLoadHint.h"
#include "UI/Views/Common/EditorRhiGeometry.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorCanvasFrame.h"
#include "UI/Views/Common/EditorCanvasRaster.h"
#include "UI/Views/TrackEditor/TrackClipPaintCache.h"
#include "UI/Views/Common/EditorStrokeRasterizer.h"

#include <QCoreApplication>
#include <QImage>
#include <QPainter>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTextStream>
#include <QThreadPool>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>

namespace {

    bool equalVertex(const EditorRhiSolidVertex &lhs, const EditorRhiSolidVertex &rhs) {
        return lhs.x == rhs.x && lhs.y == rhs.y && lhs.r == rhs.r && lhs.g == rhs.g &&
               lhs.b == rhs.b && lhs.a == rhs.a && lhs.coverage == rhs.coverage;
    }

    double twiceTriangleArea(const EditorRhiSolidVertex &a, const EditorRhiSolidVertex &b,
                             const EditorRhiSolidVertex &c) {
        return std::abs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
    }
}

// The title band determines the painted strip and the inline rename target.
void EditorRenderingTests::clipTitleBandGeometry() {
    using namespace EditorItemGeometry;

    // A full-height clip keeps a band of exactly the title height at its top.
    const QRectF tall(4.0, 8.0, 300.0, 69.6);
    QVERIFY(clipHasTitleStrip(tall));
    QCOMPARE(clipTitleBand(tall), QRectF(4.0, 8.0, 300.0, clipTitleHeight));

    // Exactly at the threshold the title is still drawn as its own strip.
    const QRectF threshold(4.0, 8.0, 120.0, clipTitleHeight + clipTitleStripMinPreviewHeight);
    QVERIFY(clipHasTitleStrip(threshold));
    // One logical pixel shorter and the title is centred over the whole body,
    // which is when the body keeps the ordinary clip gestures.
    auto shortClip = threshold;
    shortClip.setHeight(shortClip.height() - 1.0);
    QVERIFY(!clipHasTitleStrip(shortClip));

    // Degenerate rects have nothing to target.
    QVERIFY(clipTitleBand({}).isEmpty());
    QVERIFY(!clipHasTitleStrip({}));
    QVERIFY(clipTitleBand(QRectF(0.0, 0.0, 10.0, 0.0)).isEmpty());
    // A band never grows past the rect it belongs to.
    const QRectF flat(0.0, 0.0, 10.0, 8.0);
    QCOMPARE(clipTitleBand(flat).height(), flat.height());
    QVERIFY(!clipHasTitleStrip(flat));

    // Physical and logical units meet through scaledRect, which QRectF itself
    // cannot express (it has no division operator).
    QCOMPARE(scaledRect(QRectF(10.0, 20.0, 100.0, 50.0), 0.5), QRectF(5.0, 10.0, 50.0, 25.0));
    QVERIFY(scaledRect(tall, 0.0).isEmpty());

    const QImage references(QStringLiteral(":/rendering-references/clip-edges.png"));
    const QSize viewport(190, 110);
    QCOMPARE(references.size(), viewport * 2);
    TrackClipPaintCache cache;
    const QColor background(36, 38, 44), body(170, 120, 210, 64), border(230, 220, 255);
    const QSizeF sizes[]{QSizeF(48.8, 36.6), QSizeF(172.8, 93.6)};
    for (int row = 0; row < 2; ++row) {
        const QRectF bounds(QPointF(7.6, 4.2), sizes[row]);
        for (int column = 0; column < 2; ++column) {
            const QPointF camera(column * 0.5, column * 0.5);
            EditorRhiFrameData frame;
            frame.clearColor = background;
            frame.physicalCameraOffset = camera;
            cache.append(frame.solidVertices, bounds, camera, QRectF(QPointF(), viewport),
                         {body, {}, border, 6.0, 0.0, 1.8});
            frame.drawList.finish(frame.solidVertices.size());
            const auto result = rasterizeEditorCanvas(frame, viewport);
            QCOMPARE(result.size(), viewport);
            const auto expected = references.copy(column * viewport.width(), row * viewport.height(),
                                                   viewport.width(), viewport.height());
            for (int y = 0; y < result.height(); ++y) {
                for (int x = 0; x < result.width(); ++x) {
                    const auto actual = result.pixelColor(x, y);
                    const auto native = expected.pixelColor(x, y);
                    const auto difference =
                        std::max({std::abs(actual.red() - native.red()),
                                  std::abs(actual.green() - native.green()),
                                  std::abs(actual.blue() - native.blue())});
                    QVERIFY2(difference <= 3, qPrintable(QStringLiteral("Clip pixel (%1, %2)")
                                                            .arg(x).arg(y)));
                }
            }
        }
    }
}

void EditorRenderingTests::croppedPitchDashesRemainContinuous_data() {
    QTest::addColumn<bool>("busy");
    QTest::newRow("available-workers") << false;
    QTest::newRow("busy-workers") << true;
}

void EditorRenderingTests::croppedPitchDashesRemainContinuous() {
    QFETCH(bool, busy);
    auto *pool = QThreadPool::globalInstance();
    const auto previousLimit = pool->maxThreadCount();
    pool->setMaxThreadCount(2);
    QSemaphore started, resume;
    const auto finished = std::make_shared<QSemaphore>();
    const int workers = busy ? 2 : 0;
    for (int i = 0; i < workers; ++i) {
        pool->start([&, finished] {
            started.release();
            resume.acquire();
            finished->release();
        });
    }
    const auto restore = qScopeGuard([&] {
        resume.release(workers);
        finished->acquire(workers);
        pool->setMaxThreadCount(previousLimit);
    });
    QVERIFY(started.tryAcquire(workers, 5000));
    const QSize size(1860, 100);
    const qreal dpr = 1.5;
    const QPointF camera(13907.25, 74.625);
    QVector<QPointF> points;
    for (int x = -12; x < size.width() + 12; x += 4) {
        const QPointF pixel(x + 0.25, 48.125 + 13.0 * std::sin(x / 41.0));
        points.append(camera + pixel);
    }
    QPen pen(Qt::white, 1.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    pen.setDashPattern({4, 3});
    pen.setDashOffset(0.375);
    const QImage reference(QStringLiteral(":/rendering-references/pitch-dashes.png"));
    QCOMPARE(reference.size(), size);

    QVector<quint8> coverage(size.width(), 255);
    std::fill(coverage.begin() + 431, coverage.begin() + 477, 0);
    coverage[477] = 128;
    QImage actual(size, QImage::Format_RGBA8888_Premultiplied);
    actual.fill(Qt::transparent);
    QPainter compositor(&actual);
    const auto tiles = EditorStrokeRasterizer::render(points, size, camera, dpr, pen, coverage);
    for (const auto &tile : tiles)
        compositor.drawImage(QRect(tile.viewportOrigin, tile.mask.size()), tile.mask,
                             tile.mask.rect());
    compositor.end();
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            const int expected = (qAlpha(reference.pixel(x, y)) * coverage[x] + 127) / 255;
            const int observed = qAlpha(actual.pixel(x, y));
            QVERIFY2(qAbs(observed - expected) <= 5,
                     qPrintable(QStringLiteral("Coverage at (%1, %2) was %3, expected %4")
                                    .arg(x).arg(y).arg(observed).arg(expected)));
        }
    }
}

void EditorRenderingTests::minimumItemGeometry() {
    const QRectF clipRect(0.0, 0.0, 10.0, 10.0);
    const QRectF ordinaryNoteModelRect(2.0, 3.0, 10.0, 8.0);
    const auto ordinaryNoteRect = EditorItemGeometry::notePaintRect(ordinaryNoteModelRect);
    QVERIFY2((ordinaryNoteRect == QRectF(3.5, 4.5, 7.0, 5.0)),
             "rounded item padding must preserve ordinary geometry");

    const QRectF minimumNoteModelRect(4.0, 3.0, 0.25, 8.0);
    const auto minimumNoteRect = EditorItemGeometry::notePaintRect(minimumNoteModelRect);
    QVERIFY2((minimumNoteRect == QRectF(3.625, 4.5, 1.0, 5.0) &&
              minimumNoteRect.center().x() == minimumNoteModelRect.center().x()),
             "a subpixel note must use a centered one-pixel visual body");
    const QRectF minimumClipModelRect(4.0, 3.0, 0.25, 8.0);
    const auto minimumClipRect = EditorItemGeometry::clipPaintRect(minimumClipModelRect);
    const QRectF expectedMinimumClipRect(3.625, 3.0 + EditorItemGeometry::clipVerticalPadding, 1.0,
                                         8.0 - EditorItemGeometry::clipVerticalPadding * 2.0);
    QVERIFY2((minimumClipRect == expectedMinimumClipRect &&
              minimumClipRect.center().x() == minimumClipModelRect.center().x()),
             "a subpixel clip must use a centered one-pixel visual body");

    const QRectF zoomedNoteModelRect(4.0, 3.0, 20.0, 8.0);
    const auto zoomedNoteRect = EditorItemGeometry::notePaintRect(zoomedNoteModelRect);
    QVERIFY2(
        (zoomedNoteRect.width() ==
         zoomedNoteModelRect.width() - EditorItemGeometry::noteBorderWidth * 2.0),
        "a zoomed one-tick note must use its scaled model width instead of the visual minimum");
    const QRectF zoomedClipModelRect(4.0, 3.0, 20.0, 8.0);
    const auto zoomedClipRect = EditorItemGeometry::clipPaintRect(zoomedClipModelRect);
    QVERIFY2(
        (zoomedClipRect.width() ==
         zoomedClipModelRect.width() - EditorItemGeometry::clipHorizontalPadding * 2.0),
        "a zoomed one-tick clip must use its scaled model width instead of the visual minimum");
    const auto highDpiNoteRect =
        EditorItemGeometry::notePaintRect(QRectF(8.0, 6.0, 0.5, 16.0), 2.0);
    QVERIFY2(
        (highDpiNoteRect == QRectF(minimumNoteRect.topLeft() * 2.0, minimumNoteRect.size() * 2.0)),
        "minimum visual geometry must scale with the device pixel ratio");

    QVERIFY2((EditorItemGeometry::notePaintRect(QRectF(4.0, 3.0, 0.0, 8.0)).isEmpty()),
             "visual styling must not revive zero-width model geometry");
    QVERIFY2((EditorItemGeometry::adaptiveCornerRadius(
                  minimumNoteRect, EditorItemGeometry::noteCornerRadius) == 0.5 &&
              EditorItemGeometry::adaptiveCornerRadius(
                  minimumClipRect, EditorItemGeometry::clipCornerRadius) == 0.5 &&
              EditorItemGeometry::adaptiveCornerRadius(QRectF(0.0, 0.0, 4.0, 20.0), 6.0) == 2.0),
             "rounded item corners must adapt to the available width and height");

    QVector<EditorRhiSolidVertex> minimumRoundedClip;
    EditorRhiGeometry::appendRoundedRect(minimumRoundedClip, minimumClipRect,
                                         EditorItemGeometry::adaptiveCornerRadius(
                                             minimumClipRect, EditorItemGeometry::clipCornerRadius),
                                         QColor(255, 255, 255));
    QVERIFY2((minimumRoundedClip.size() > 6),
             "a narrow rounded item must not fall back to a square rectangle");
    QVERIFY2(
        (std::any_of(minimumRoundedClip.cbegin(), minimumRoundedClip.cend(),
                     [](const EditorRhiSolidVertex &value) { return value.coverage == 0.0f; })),
        "a narrow rounded item must retain antialiased corner coverage");

    TrackClipPaintCache cache;
    EditorRhiFrameData frame;
    frame.clearColor = Qt::black;
    const QSize viewport(32, 80);
    const auto narrow = EditorItemGeometry::clipPaintRect(QRectF(14, 4, 0.25, 72));
    cache.append(frame.solidVertices, narrow, {}, QRectF(QPointF(), viewport),
                 {Qt::white, {}, Qt::white,
                  EditorItemGeometry::adaptiveCornerRadius(narrow, EditorItemGeometry::clipCornerRadius),
                  0, EditorItemGeometry::clipBorderWidth});
    frame.drawList.finish(frame.solidVertices.size());
    const auto narrowClip = rasterizeEditorCanvas(frame, viewport);
    QRect ink;
    for (int y = 0; y < narrowClip.height(); ++y)
        for (int x = 0; x < narrowClip.width(); ++x)
            if (qRed(narrowClip.pixel(x, y)) > 0)
                ink |= QRect(x, y, 1, 1);
    QVERIFY2(ink.width() >= 2 && ink.width() <= 4,
             "a one-tick clip must remain visible without flaring at the corners");

    QVector<EditorRhiSolidVertex> minimumRoundedNote;
    EditorRhiGeometry::appendRoundedRect(minimumRoundedNote, minimumNoteRect,
                                         EditorItemGeometry::adaptiveCornerRadius(
                                             minimumNoteRect, EditorItemGeometry::noteCornerRadius),
                                         Qt::white);
    QVERIFY2(
        (minimumRoundedNote.size() > 6 &&
         std::any_of(minimumRoundedNote.cbegin(), minimumRoundedNote.cend(),
                     [](const EditorRhiSolidVertex &value) { return value.coverage == 0.0f; })),
        "a minimum-width RHI note must retain antialiased rounded corners");
}

void EditorRenderingTests::triangleClipping() {
    const QRectF clipRect(0.0, 0.0, 10.0, 10.0);
    const QVector<EditorRhiSolidVertex> inside{
        {1.0f, 1.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f},
        {8.0f, 1.0f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f},
        {1.0f, 8.0f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f},
    };
    QVector<EditorRhiSolidVertex> accepted;
    EditorRhiGeometry::appendClippedTriangles(accepted, inside, clipRect);
    QVERIFY2((accepted.size() == inside.size()), "fully visible triangles must be appended intact");
    if (accepted.size() == inside.size()) {
        for (qsizetype index = 0; index < inside.size(); ++index)
            QVERIFY2((equalVertex(accepted[index], inside[index])),
                     "the clipping fast path must preserve every vertex attribute");
    }

    const QVector<EditorRhiSolidVertex> outside{
        {-8.0f, 1.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f},
        {-2.0f, 1.0f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f},
        {-3.0f, 8.0f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f},
    };
    QVector<EditorRhiSolidVertex> rejected;
    EditorRhiGeometry::appendClippedTriangles(rejected, outside, clipRect);
    QVERIFY2((rejected.isEmpty()), "fully hidden triangles must be rejected as a batch");

    const QVector<EditorRhiSolidVertex> intersecting{
        {-2.0f, 2.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f},
        {5.0f,  2.0f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f},
        {2.0f,  8.0f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f},
    };
    QVector<EditorRhiSolidVertex> clipped;
    EditorRhiGeometry::appendClippedTriangles(clipped, intersecting, clipRect);
    QVERIFY2((clipped.size() == 6), "a triangle crossing one clip edge must become two triangles");
    for (const auto &value : clipped) {
        QVERIFY2((clipRect.contains(QPointF(value.x, value.y))),
                 "partially clipped vertices must stay inside the clip rectangle");
        QVERIFY2((value.coverage >= 0.5f && value.coverage <= 0.7f),
                 "clipping must interpolate coverage without leaving the source range");
    }
}

void EditorRenderingTests::roundedStrokeClipping() {
    const QRectF clipRect(0.0, 0.0, 10.0, 10.0);
    QVector<EditorRhiSolidVertex> roundedStroke;
    EditorRhiGeometry::appendRoundedRectStroke(roundedStroke, QRectF(2.0, -2.0, 6.0, 8.0), 2.0, 1.2,
                                               QColor(255, 255, 255));
    QVector<EditorRhiSolidVertex> clippedRoundedStroke;
    EditorRhiGeometry::appendClippedTriangles(clippedRoundedStroke, roundedStroke, clipRect);
    QVERIFY2((!clippedRoundedStroke.isEmpty()),
             "a partially visible rounded stroke must retain visible geometry");
    for (const auto &value : clippedRoundedStroke) {
        QVERIFY2((clipRect.contains(QPointF(value.x, value.y))),
                 "clipped rounded-stroke vertices must stay inside the clip rectangle");
    }
    QVERIFY2(
        (std::any_of(clippedRoundedStroke.cbegin(), clippedRoundedStroke.cend(),
                     [](const EditorRhiSolidVertex &value) { return value.coverage == 0.0f; })),
        "clipping must preserve rounded-stroke antialiasing coverage");
}

void EditorRenderingTests::hairlineDeduplication() {
    const QRectF clipRect(0.0, 0.0, 10.0, 10.0);
    QVector<EditorRhiSolidVertex> hairline;
    EditorRhiGeometry::appendAntialiasedHairline(hairline,
                                                 {
                                                     {2.0, 5.0},
                                                     {8.0, 5.0}
    },
                                                 QColor(255, 255, 255));
    QVERIFY2((!hairline.isEmpty() && hairline.size() % 3 == 0),
             "a single hairline segment must omit zero-area stroke and cap triangles");
    for (qsizetype index = 0; index + 2 < hairline.size(); index += 3) {
        QVERIFY2(
            (twiceTriangleArea(hairline[index], hairline[index + 1], hairline[index + 2]) > 1e-6),
            "hairline geometry must not contain degenerate triangles");
    }

    QVector<EditorRhiSolidVertex> joinedHairline;
    EditorRhiGeometry::appendAntialiasedHairline(joinedHairline,
                                                 {
                                                     {2.0, 5.0},
                                                     {5.0, 3.0},
                                                     {8.0, 5.0}
    },
                                                 QColor(255, 255, 255));
    QVERIFY2((!joinedHairline.isEmpty() && joinedHairline.size() % 3 == 0),
             "a joined hairline must produce complete triangles");
    for (qsizetype index = 0; index + 2 < joinedHairline.size(); index += 3) {
        QVERIFY2((twiceTriangleArea(joinedHairline[index], joinedHairline[index + 1],
                                    joinedHairline[index + 2]) > 1e-6),
                 "joined hairline geometry must not contain degenerate triangles");
    }

    QVector<EditorRhiSolidVertex> deduplicatedHairline;
    EditorRhiGeometry::appendAntialiasedHairline(deduplicatedHairline,
                                                 {
                                                     {2.0, 5.0},
                                                     {2.0, 5.0},
                                                     {8.0, 5.0}
    },
                                                 QColor(255, 255, 255));
    QVERIFY2((deduplicatedHairline.size() == hairline.size()),
             "duplicate hairline points must be removed before tessellation");
    if (deduplicatedHairline.size() == hairline.size()) {
        for (qsizetype index = 0; index < hairline.size(); ++index) {
            QVERIFY2((equalVertex(deduplicatedHairline[index], hairline[index])),
                     "duplicate removal must preserve the generated hairline vertices");
        }
    }
}

void EditorRenderingTests::shortStrokeEndCaps() {
    const QRectF clipRect(0.0, 0.0, 10.0, 10.0);
    const QVector<QPointF> shortEndpointSegments{
        {2.0,  5.0},
        {2.25, 5.0},
        {7.75, 5.0},
        {8.0,  5.0}
    };
    const QVector<QPointF> simplifiedEndpointSegments{
        {2.0, 5.0},
        {8.0, 5.0}
    };
    QVector<EditorRhiSolidVertex> adjustedFlatCap;
    EditorRhiGeometry::appendAntialiasedStroke(adjustedFlatCap, shortEndpointSegments, 1.5,
                                               QColor(255, 255, 255), 1.0, 3.0, Qt::FlatCap,
                                               Qt::RoundJoin);
    QVector<EditorRhiSolidVertex> simplifiedFlatCap;
    EditorRhiGeometry::appendAntialiasedStroke(simplifiedFlatCap, simplifiedEndpointSegments, 1.5,
                                               QColor(255, 255, 255), 1.0, 3.0, Qt::FlatCap,
                                               Qt::RoundJoin);
    QVERIFY2((adjustedFlatCap.size() == simplifiedFlatCap.size()),
             "flat caps must merge endpoint joins inside their antialiasing region");
    if (adjustedFlatCap.size() == simplifiedFlatCap.size()) {
        for (qsizetype index = 0; index < adjustedFlatCap.size(); ++index) {
            QVERIFY2((equalVertex(adjustedFlatCap[index], simplifiedFlatCap[index])),
                     "merged flat-cap endpoint joins must preserve the simplified stroke geometry");
        }
    }

    QVector<EditorRhiSolidVertex> shortSquareCap;
    EditorRhiGeometry::appendAntialiasedStroke(shortSquareCap, shortEndpointSegments, 1.5,
                                               QColor(255, 255, 255), 1.0, 3.0, Qt::SquareCap,
                                               Qt::RoundJoin);
    QVector<EditorRhiSolidVertex> simplifiedSquareCap;
    EditorRhiGeometry::appendAntialiasedStroke(simplifiedSquareCap, simplifiedEndpointSegments, 1.5,
                                               QColor(255, 255, 255), 1.0, 3.0, Qt::SquareCap,
                                               Qt::RoundJoin);
    QVERIFY2((shortSquareCap.size() > simplifiedSquareCap.size()),
             "square caps must preserve endpoint joins outside their antialiasing region");
}

void EditorRenderingTests::subpixelOverlayCoverage() {
    const QRectF clipRect(0.0, 0.0, 10.0, 10.0);
    const QColor overlayColor(12, 34, 56, 192);
    QVector<EditorRhiOverlayRect> overlayRects;
    EditorRhiGeometry::appendAntialiasedVerticalOverlay(overlayRects, 4.25, 2.0, 12.0, 1.0,
                                                        overlayColor);
    QVERIFY2((overlayRects.size() == 2),
             "a subpixel vertical overlay must split coverage across adjacent pixels");
    if (overlayRects.size() == 2) {
        QVERIFY2((overlayRects[0].physicalViewportRect == QRectF(3.0, 2.0, 1.0, 10.0) &&
                  overlayRects[0].color == overlayColor && overlayRects[0].coverage == 0.25f),
                 "the leading overlay pixel must preserve its rectangle, color, and coverage");
        QVERIFY2((overlayRects[1].physicalViewportRect == QRectF(4.0, 2.0, 1.0, 10.0) &&
                  overlayRects[1].color == overlayColor && overlayRects[1].coverage == 0.75f),
                 "the trailing overlay pixel must preserve its rectangle, color, and coverage");
    }
    QVector<EditorRhiOverlayRect> hiddenOverlayRects;
    EditorRhiGeometry::appendAntialiasedVerticalOverlay(hiddenOverlayRects, 4.25, 2.0, 12.0, 1.0,
                                                        Qt::transparent);
    QVERIFY2((hiddenOverlayRects.isEmpty()),
             "transparent overlays must not produce draw rectangles");
}

void EditorRenderingTests::antialiasedCircle() {
    const QRectF clipRect(0.0, 0.0, 10.0, 10.0);
    QVector<EditorRhiSolidVertex> circle;
    const QPointF circleCenter(4.0, 5.0);
    EditorRhiGeometry::appendAntialiasedCircle(circle, circleCenter, 3.0, QColor(255, 255, 255));
    QVERIFY2((!circle.isEmpty() && circle.size() % 3 == 0),
             "a circle must produce complete antialiased triangles");
    for (qsizetype index = 0; index + 2 < circle.size(); index += 3) {
        QVERIFY2((twiceTriangleArea(circle[index], circle[index + 1], circle[index + 2]) > 1e-6),
                 "circle geometry must not contain degenerate triangles");
    }
    for (const auto &value : circle) {
        QVERIFY2((std::hypot(value.x - circleCenter.x(), value.y - circleCenter.y()) <= 3.7501),
                 "circle vertices must stay inside the feathered radius");
        QVERIFY2((value.coverage == 0.0f || value.coverage == 1.0f),
                 "circle coverage must preserve the opaque core and transparent feather edge");
    }
}

void EditorRenderingTests::audioLoadHintRing() {
    // The ring and the text are laid out as one block centred inside the hint area
    const QRectF labelRect(0.0, 0.0, 200.0, 40.0);
    constexpr double textWidth = 60.0;
    const auto block = AudioLoadHint::layout(labelRect, textWidth, 1.0);
    const auto blockWidth = AudioLoadHint::ringDiameter + AudioLoadHint::ringTextGap + textWidth;
    QCOMPARE(block.ringCenter.y(), labelRect.center().y());
    QCOMPARE(block.ringRadius,
             (AudioLoadHint::ringDiameter - AudioLoadHint::ringStrokeWidth) * 0.5);
    QCOMPARE(block.ringCenter.x(),
             labelRect.center().x() - blockWidth * 0.5 + AudioLoadHint::ringDiameter * 0.5);
    QCOMPARE(block.textLeft + textWidth, labelRect.center().x() - blockWidth * 0.5 + blockWidth);
    QVERIFY2((block.textLeft > block.ringCenter.x() + block.ringRadius),
             "the text must start clear of the ring stroke");

    // A physical-pixel layout is the logical one scaled, so both backends agree on the proportions
    const auto scaled = AudioLoadHint::layout(QRectF(0.0, 0.0, 400.0, 80.0), textWidth * 2.0, 2.0);
    QCOMPARE(scaled.ringRadius, block.ringRadius * 2.0);
    QCOMPARE(scaled.ringCenter.x(), block.ringCenter.x() * 2.0);

    // The arc keeps the sweep of the ProgressIndicator ring, its points sit on the layout's circle,
    // and it ends where headDegrees() says, measured clockwise from twelve o'clock
    const QPointF center(30.0, 30.0);
    constexpr double radius = 5.0;
    const auto quarterTurn = std::numbers::pi / 180.0;
    for (const auto elapsed : {0, 250, 1000, 3333}) {
        const auto sweep = AudioLoadHint::sweepDegrees(elapsed);
        QVERIFY2((sweep >= 30.0 && sweep <= 90.0), "the sweep must stay inside the designed range");
        const auto arc = AudioLoadHint::arcCenterline(center, radius, elapsed);
        QVERIFY2((arc.size() >= 2), "the arc needs at least one segment");
        for (const auto &point : arc) {
            const auto distance = std::hypot(point.x() - center.x(), point.y() - center.y());
            QVERIFY2((std::abs(distance - radius) < 0.001),
                     "arc points must stay on the ring centreline");
        }
        const auto headRadians = AudioLoadHint::headDegrees(elapsed) * quarterTurn;
        const QPointF expectedHead(center.x() + radius * std::sin(headRadians),
                                   center.y() - radius * std::cos(headRadians));
        QVERIFY2((std::abs(arc.constLast().x() - expectedHead.x()) < 0.001 &&
                  std::abs(arc.constLast().y() - expectedHead.y()) < 0.001),
                 "the arc must end at the head angle");
    }

    // The track is a closed circle, so the soft-geometry stroke joins its ends
    const auto track = AudioLoadHint::trackCenterline(center, radius);
    QVERIFY2((track.size() > 8), "the track needs enough segments to read as a circle");
    QVERIFY2((std::hypot(track.constFirst().x() - track.constLast().x(),
                         track.constFirst().y() - track.constLast().y()) < 0.001),
             "the track must close on itself");
}
