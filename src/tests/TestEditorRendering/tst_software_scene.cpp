#include "tst_editor_rendering.h"
#include "UI/Views/Common/EditorCanvasItem.h"
#include "UI/Views/Common/EditorCanvasRaster.h"
#include "UI/Views/Common/EditorGeometry.h"

#include <QQuickWindow>
#include <QScopeGuard>
#include <QThreadPool>
#include <QtTest/QTest>
#include <algorithm>

namespace {
    class Surface final : public EditorCanvasItem {
    public:
        using EditorCanvasItem::EditorCanvasItem;

        void movePlayhead() {
            playheadX = 90;
            requestFrame();
        }

        void setPreviousPlayhead(qreal x) {
            previousX = x;
            requestSnapshot();
        }

        void showPreview(bool visible) {
            preview = visible;
            requestSceneOverlay();
        }

    private:
        void rebuildSnapshot(EditorCanvasFrame &frame) override {
            const auto d = deviceScale();
            frame = {};
            frame.clearColor = QColor(10, 20, 150);
            EditorGeometry::appendRect(frame.solidVertices, QRectF(4 * d, 4 * d, 36 * d, 18 * d),
                                       QColor(175, 25, 35));
            EditorGeometry::appendOutlinedRectQuad(frame.roundedRects,
                                                   QRectF(48 * d, 4 * d, 30 * d, 22 * d), 5 * d,
                                                   2 * d, QColor(50, 160, 90), Qt::white);
            frame.drawList.appendRoundedRect(0, frame.roundedRects.size(),
                                             frame.solidVertices.size());

            // Each channel has different coverage, like a display-rasterized glyph.
            EditorTextureBatch mask;
            mask.pageId = 0;
            mask.image = QImage(2, 2, QImage::Format_RGBA8888_Premultiplied);
            mask.image.fill(QColor(255, 0, 128));
            const auto vertex = [d](float x, float y, float u, float v) {
                return EditorTextVertex{float(x * d), float(y * d), u, v, 1, 1, 1, 1};
            };
            mask.vertices = {vertex(16, 8, 0, 0), vertex(36, 8, 1, 0),  vertex(36, 18, 1, 1),
                             vertex(16, 8, 0, 0), vertex(36, 18, 1, 1), vertex(16, 18, 0, 1)};
            frame.textureBatches = {mask};
            frame.drawList.appendTexture({0, 0, 6, QColor(225, 210, 85)},
                                         frame.solidVertices.size());
            frame.drawList.appendOverlay(frame.solidVertices.size());
            EditorGeometry::appendRect(frame.solidVertices, QRectF(28 * d, 9 * d, 6 * d, 8 * d),
                                       QColor(40, 90, 230));
            for (const auto &[point, coverage] : {
                     std::pair{QPointF(5,  26), 0.0f},
                     std::pair{QPointF(35, 26), 1.0f},
                     std::pair{QPointF(5,  35), 1.0f}
            })
                frame.solidVertices.append(
                    {float(point.x() * d), float(point.y() * d), 1, 0, 0, 1, coverage});
            appendPreviousPlayhead(frame.solidVertices, previousX * d, {}, Qt::white);
            frame.drawList.finish(frame.solidVertices.size());
        }

        void rebuildSceneOverlay(QVector<EditorSolidVertex> &vertices) override {
            const auto d = deviceScale();
            if (preview)
                EditorGeometry::appendRect(vertices, QRectF(20 * d, 9 * d, 12 * d, 8 * d),
                                           Qt::cyan);
        }

        void appendPlaybackOverlay(QVector<EditorOverlayRect> &overlay) const override {
            const auto d = deviceScale();
            overlay.append({QRectF(playheadX * d, 0, 3 * d, height() * d), Qt::yellow});
        }

        int playheadX = 85;
        qreal previousX = -10;
        bool preview = false;
    };
}

void EditorRenderingTests::presentsGeometryTextAndPlaybackInDrawOrder() {
    QQuickWindow window;
    window.resize(100, 64);
    Surface canvas(window.contentItem());
    canvas.setSize(window.size());
    window.create();
    auto image = window.grabWindow();
    QVERIFY(!image.isNull());
    const auto pixel = [&](int x, int y) {
        return image.pixelColor(qRound(qreal(x) * image.width() / window.width()),
                                qRound(qreal(y) * image.height() / window.height()));
    };
    QCOMPARE(pixel(6, 10), QColor(175, 25, 35));
    QCOMPARE(pixel(22, 12), QColor(225, 25, 60));
    QCOMPARE(pixel(30, 12), QColor(40, 90, 230));
    QCOMPARE(pixel(60, 14), QColor(50, 160, 90));
    QCOMPARE(pixel(48, 14), QColor(Qt::white));
    const auto feather = pixel(15, 28);
    QVERIFY(feather.red() > 120 && feather.red() < 195);
    QVERIFY(feather.blue() > 35 && feather.blue() < 90);
    QCOMPARE(pixel(86, 28), QColor(Qt::yellow));
    canvas.movePlayhead();
    image = window.grabWindow();
    QVERIFY(!image.isNull());
    QCOMPARE(pixel(91, 28), QColor(Qt::yellow));
    QCOMPARE(pixel(86, 28), QColor(10, 20, 150));
    QCOMPARE(pixel(22, 12), QColor(225, 25, 60));
    canvas.showPreview(true);
    image = window.grabWindow();
    QCOMPARE(pixel(22, 12), QColor(Qt::cyan));
    QCOMPARE(pixel(30, 12), QColor(40, 90, 230));
    canvas.showPreview(false);
    image = window.grabWindow();
    QCOMPARE(pixel(22, 12), QColor(225, 25, 60));
    canvas.setPreviousPlayhead(96.25);
    image = window.grabWindow();
    QVERIFY(!image.isNull());
    int dashStarts = 0;
    bool previousInk = false;
    for (int y = 0; y < 64; ++y) {
        const bool ink = pixel(96, y).red() > 32;
        if (ink && !previousInk)
            ++dashStarts;
        previousInk = ink;
    }
    QVERIFY(dashStarts > 1);
    QCOMPARE(pixel(91, 28), QColor(Qt::yellow));
}

void EditorRenderingTests::roundedOutlinesRespectNarrowBoundsAndTranslucency() {
    EditorCanvasFrame frame;
    frame.clearColor = Qt::black;
    const QColor fill(0, 0, 255), border(255, 0, 0, 128);
    EditorGeometry::appendOutlinedRectQuad(frame.roundedRects, {8, 6, 28, 16}, 6, 4, fill, border);
    EditorGeometry::appendOutlinedRectQuad(frame.roundedRects, {44, 6, 2, 16}, 6, 0, fill, border);
    frame.drawList.appendRoundedRect(0, frame.roundedRects.size(), 0);
    const auto image = rasterizeEditorCanvas(frame, {52, 30});

    // The pen covers both sides of the edge and blends over the body on the inside.
    const auto outside = image.pixelColor(20, 5);
    const auto inside = image.pixelColor(20, 7);
    QVERIFY(outside.red() > 110 && outside.blue() < 10);
    QVERIFY(inside.red() > 110 && inside.blue() > 110);
    QVERIFY(image.pixelColor(20, 14).blue() > 240);
    QVERIFY(image.pixelColor(8, 6).blue() < 30);
    QVERIFY(image.pixelColor(44, 14).blue() > 240);
    QVERIFY(image.pixelColor(43, 14).red() < 10);
    QVERIFY(image.pixelColor(46, 14).blue() < 10);
}

void EditorRenderingTests::largeCanvasRetainsLayerCoverageAcrossAllRows() {
    auto *pool = QThreadPool::globalInstance();
    const auto savedLimit = pool->maxThreadCount();
    const auto restore = qScopeGuard([&] { pool->setMaxThreadCount(savedLimit); });
    pool->setMaxThreadCount(3);

    const QSize size(1536, 1025);
    const QColor background(24, 32, 48);
    const QColor fill(57, 87, 129);
    const QRectF rect(54.5, 27.25, 640, 970);
    constexpr qreal radius = 310;
    const QPointF camera(127.5, 93.25);
    EditorCanvasFrame frame;
    frame.clearColor = background;
    frame.physicalCameraOffset = camera;
    EditorGeometry::appendOutlinedRectQuad(frame.roundedRects, rect.translated(camera), radius, 0,
                                           fill, Qt::transparent);
    frame.drawList.appendRoundedRect(0, frame.roundedRects.size(), 0);

    EditorTextureBatch stripe;
    stripe.pageId = -2;
    stripe.image = QImage(1, size.height(), QImage::Format_RGBA8888_Premultiplied);
    const auto corner = [camera](int x, int y, float u, float v) {
        return EditorTextVertex{float(x + camera.x()), float(y + camera.y()), u, v, 1, 1, 1, 1};
    };
    const auto h = size.height();
    constexpr int stripeX = 370;
    const auto a = corner(stripeX, 0, 0, 0), b = corner(stripeX + 1, 0, 1, 0);
    const auto c = corner(stripeX + 1, h, 1, 1), d = corner(stripeX, h, 0, 1);
    stripe.vertices = {a, b, c, a, c, d};
    stripe.image.fill(Qt::white);
    frame.textureBatches.append(stripe);
    frame.drawList.appendTexture({-2, 0, 6, Qt::white}, 0);
    const auto result = rasterizeEditorCanvas(frame, size);
    QCOMPARE(result.size(), size);
    for (int y = 0; y < h; ++y) {
        if (y == qFloor(rect.top()) || y == qFloor(rect.bottom()))
            continue;
        const QColor base = y > rect.top() && y < rect.bottom() ? fill : background;
        QCOMPARE(result.pixelColor(stripeX - 1, y), base);
        QCOMPARE(result.pixelColor(stripeX, y), QColor(Qt::white));
    }
}
