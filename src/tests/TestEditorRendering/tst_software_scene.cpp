#include "UI/Views/Common/EditorCanvasItem.h"
#include "UI/Views/Common/EditorRhiGeometry.h"

#include <QQuickWindow>
#include <QtTest/QTest>

namespace {
    class Surface final : public EditorCanvasItem {
    public:
        using EditorCanvasItem::EditorCanvasItem;
        void movePlayhead() {
            playheadX = 90;
            requestFrame();
        }

    private:
        void rebuildSnapshot(EditorRhiFrameData &frame) override {
            const auto d = deviceScale();
            frame = {};
            frame.clearColor = QColor(10, 20, 150);
            EditorRhiGeometry::appendRect(frame.solidVertices, QRectF(4 * d, 4 * d, 36 * d, 18 * d),
                                          QColor(175, 25, 35));
            EditorRhiGeometry::appendOutlinedRectQuad(
                frame.roundedRects, QRectF(48 * d, 4 * d, 30 * d, 22 * d), 5 * d, 2 * d,
                QColor(50, 160, 90), Qt::white);
            frame.drawList.appendRoundedRect(0, frame.roundedRects.size(), frame.solidVertices.size());

            // Each channel has different coverage, like a display-rasterized glyph.
            EditorRhiTextureBatch mask;
            mask.pageId = 0;
            mask.image = QImage(2, 2, QImage::Format_RGBA8888_Premultiplied);
            mask.image.fill(QColor(255, 0, 128));
            const auto vertex = [d](float x, float y, float u, float v) {
                return EditorRhiTextVertex{float(x * d), float(y * d), u, v, 1, 1, 1, 1};
            };
            mask.vertices = {vertex(16, 8, 0, 0), vertex(36, 8, 1, 0), vertex(36, 18, 1, 1),
                             vertex(16, 8, 0, 0), vertex(36, 18, 1, 1), vertex(16, 18, 0, 1)};
            frame.textureBatches = {mask};
            frame.drawList.appendTexture({0, 0, 6, QColor(225, 210, 85)}, frame.solidVertices.size());
            EditorRhiGeometry::appendRect(frame.solidVertices, QRectF(28 * d, 9 * d, 6 * d, 8 * d),
                                          QColor(40, 90, 230));
            for (const auto &[point, coverage] :
                 {std::pair{QPointF(5, 26), 0.0f}, std::pair{QPointF(35, 26), 1.0f},
                  std::pair{QPointF(5, 35), 1.0f}})
                frame.solidVertices.append({float(point.x() * d), float(point.y() * d), 1, 0, 0,
                                            1, coverage});
            frame.drawList.finish(frame.solidVertices.size());
        }

        void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &overlay) const override {
            const auto d = deviceScale();
            overlay.append({QRectF(playheadX * d, 0, 3 * d, height() * d), Qt::yellow});
        }
        int playheadX = 85;
    };
}

class CanvasSoftwareSceneTests final : public QObject {
    Q_OBJECT
private slots:
    void presentsGeometryTextAndPlaybackInDrawOrder() {
        QQuickWindow window;
        QCOMPARE(window.rendererInterface()->graphicsApi(), QSGRendererInterface::Software);
        window.resize(100, 36);
        Surface canvas(window.contentItem());
        canvas.setSize(window.size());
        window.show();
        QTRY_VERIFY(window.isExposed());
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
        QTRY_VERIFY([&] {
            image = window.grabWindow();
            return !image.isNull() && pixel(91, 28) == QColor(Qt::yellow);
        }());
        QCOMPARE(pixel(86, 28), QColor(10, 20, 150));
        QCOMPARE(pixel(22, 12), QColor(225, 25, 60));
    }
};

QTEST_MAIN(CanvasSoftwareSceneTests)
#include "tst_software_scene.moc"
