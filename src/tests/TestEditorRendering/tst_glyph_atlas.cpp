#include "tst_editor_rendering.h"

#include <QtTest/QTest>
#include "UI/Views/Common/EditorGlyphAtlas.h"
#include "UI/Utils/ScreenTextImage.h"

#include <QApplication>
#include <QFontMetricsF>
#include <QTextStream>
#include <QPainter>
#include <QWidget>

#include <cmath>

void EditorRenderingTests::opaqueLabelsMatchTheDisplayRasterizer() {
    class Label final : public QWidget {
    public:
        void paintLabel(QPainter &painter) const {
            painter.fillRect(rect(), QColor(169, 193, 248));
            painter.setFont(font());
            painter.setPen(QColor(60, 65, 72));
            painter.drawText(QRectF(2.25, 1.5, 70, 22), Qt::AlignCenter, QStringLiteral("C4 la"));
        }
        void paintEvent(QPaintEvent *) override {
            QPainter painter(this);
            paintLabel(painter);
        }
    } label;
    label.resize(76, 26);
    auto font = label.font();
    font.setPixelSize(13);
    label.setFont(font);
    const auto display = label.grab().toImage().convertToFormat(QImage::Format_RGB32);
    QVERIFY(!display.isNull());
    ScreenTextImage candidate(QImage(display.size(), QImage::Format_RGB32));
    candidate.setDevicePixelRatio(display.devicePixelRatio());
    QPainter painter(&candidate);
    label.paintLabel(painter);
    painter.end();
    QCOMPARE(static_cast<const QImage &>(candidate), display);
}

void EditorRenderingTests::imageIconsPreserveCoverageAndReuseTexturesAcrossThemeColors() {
    QImage icon(8, 8, QImage::Format_ARGB32);
    icon.fill(Qt::transparent);
    icon.setPixelColor(2, 2, QColor(20, 60, 180, 128));
    icon.setPixelColor(3, 3, QColor(180, 60, 20, 255));
    EditorGlyphAtlas atlas;
    atlas.beginFrame();
    const auto first = atlas.appendImage(QStringLiteral("error-mark"), icon, QPointF(20.4, 30.2),
                                         Qt::white, {}, QPointF(10, 20));
    QVERIFY(first.isValid());
    QVector<EditorRhiTextureBatch> batches;
    atlas.populateTextureBatches(batches);
    QCOMPARE(batches.size(), 1);
    const auto &batch = batches.first();
    QCOMPARE(batch.vertices.size(), 6);
    const auto generation = batch.generation;
    const auto firstVertex = batch.vertices.first();
    const auto sourceOrigin = QPoint(qRound(firstVertex.u * batch.image.width()),
                                     qRound(firstVertex.v * batch.image.height()));
    for (const auto point : {QPoint(0, 0), QPoint(2, 2), QPoint(3, 3)}) {
        const auto pixel = batch.image.pixel(sourceOrigin + point);
        const auto alpha = icon.pixelColor(point).alpha();
        QCOMPARE(qAlpha(pixel), alpha);
        QCOMPARE(qRed(pixel), alpha);
        QCOMPARE(qGreen(pixel), alpha);
        QCOMPARE(qBlue(pixel), alpha);
    }
    QCOMPARE(firstVertex.x, 20.0f);
    QCOMPARE(firstVertex.y, 30.0f);
    QCOMPARE(batch.vertices.at(1).x - firstVertex.x, float(icon.width()));
    QCOMPARE(batch.vertices.at(2).y - firstVertex.y, float(icon.height()));

    atlas.beginFrame();
    const QColor themeColor(180, 40, 50);
    const auto recolored =
        atlas.appendImage(QStringLiteral("error-mark"), icon, QPointF(48, 60), themeColor, {}, {});
    QVERIFY(recolored.isValid());
    QCOMPARE(recolored.pageId, first.pageId);
    QCOMPARE(recolored.color, themeColor);
    atlas.populateTextureBatches(batches);
    QCOMPARE(batches.size(), 1);
    QCOMPARE(batches.first().generation, generation);
    QCOMPARE(batches.first().vertices.size(), 6);
    QCOMPARE(batches.first().vertices.first().u, firstVertex.u);
    QCOMPARE(batches.first().vertices.first().v, firstVertex.v);
    QCOMPARE(batches.first().vertices.first().x, 48.0f);
    QCOMPARE(batches.first().vertices.first().r, float(themeColor.redF()));
    QCOMPARE(batches.first().vertices.first().g, float(themeColor.greenF()));
    QCOMPARE(batches.first().vertices.first().b, float(themeColor.blueF()));

    atlas.clear();
    atlas.beginFrame();
    QVERIFY(
        atlas.appendImage(QStringLiteral("error-mark"), icon, QPointF(48, 60), themeColor, {}, {})
            .isValid());
    atlas.populateTextureBatches(batches);
    QCOMPARE(batches.size(), 1);
    QVERIFY(batches.first().generation > generation);
}

void EditorRenderingTests::coverageAndAtlasRows() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas atlas(QSize(64, 64), 1);
    atlas.beginFrame();
    atlas.appendText(text, font, QPointF(0, 0), Qt::white);
    atlas.appendText(distinctText, font, QPointF(0, 20), Qt::white);

    QVector<EditorRhiTextureBatch> batches;
    atlas.populateTextureBatches(batches);
    QVERIFY2((batches.size() == 1), "two small blocks must share one atlas page");
    if (batches.size() == 1) {
        bool hasCoverage = false;
        bool hasValidPremultipliedCoverage = true;
        const auto &image = batches.front().image;
        for (int y = 0; y < image.height(); ++y) {
            const auto *scanLine = image.constScanLine(y);
            for (int x = 0; x < image.width(); ++x) {
                const auto red = scanLine[x * 4];
                const auto green = scanLine[x * 4 + 1];
                const auto blue = scanLine[x * 4 + 2];
                const auto alpha = scanLine[x * 4 + 3];
                hasCoverage = hasCoverage || alpha != 0;
                hasValidPremultipliedCoverage = hasValidPremultipliedCoverage && red <= alpha &&
                                                green <= alpha && blue <= alpha;
            }
        }
        QVERIFY2((hasCoverage), "rasterized text must produce atlas coverage");
        QVERIFY2((hasValidPremultipliedCoverage),
                 "subpixel coverage must remain valid premultiplied RGBA data");

        const auto &vertices = batches.front().vertices;
        QVERIFY2((vertices.size() == 12), "both text blocks must emit one quad");
        for (const auto &vertex : vertices) {
            QVERIFY2((vertex.u >= 0.0f && vertex.u <= 1.0f),
                     "horizontal texture coordinates must stay inside the atlas");
            QVERIFY2((vertex.v >= 0.0f && vertex.v <= 1.0f),
                     "vertical texture coordinates must stay inside the atlas");
        }
        if (vertices.size() == 12)
            QVERIFY2((vertices[6].v > vertices[0].v),
                     "the second block must advance to the next atlas row");
    }
}

void EditorRenderingTests::fractionalDprAndTextureReplacement() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas fractionalAtlas(QSize(128, 128), 1);
    fractionalAtlas.beginFrame();
    fractionalAtlas.appendText(text, font, QPointF(0, 0), Qt::white, {}, 1.25);
    QVector<EditorRhiTextureBatch> fractionalBatches;
    fractionalAtlas.populateTextureBatches(fractionalBatches);
    QVERIFY2((fractionalBatches.size() == 1 && fractionalBatches.front().vertices.size() == 6),
             "fractional DPR text must emit one atlas quad");
    if (fractionalBatches.size() == 1 && fractionalBatches.front().vertices.size() == 6) {
        const auto &vertices = fractionalBatches.front().vertices;
        const auto expectedWidth = std::ceil(metrics.horizontalAdvance(text) * 1.25);
        const auto rasterWidth = vertices[1].x - vertices[0].x;
        QVERIFY2((rasterWidth >= expectedWidth && rasterWidth <= expectedWidth + 1.0),
                 "fractional DPR text width must preserve layout plus subpixel overflow");

        const auto previousGeneration = fractionalBatches.front().generation;
        fractionalAtlas.clear();
        fractionalAtlas.beginFrame();
        fractionalAtlas.appendText(distinctText, font, QPointF(0, 0), Qt::white, {}, 1.25);
        QVector<EditorRhiTextureBatch> clearedBatches;
        fractionalAtlas.populateTextureBatches(clearedBatches);
        QVERIFY2(
            (clearedBatches.size() == 1 && clearedBatches.front().generation > previousGeneration),
            "clearing an atlas must force a replacement texture upload");
    }
}

void EditorRenderingTests::subpixelPhaseCache() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas phaseAtlas(QSize(128, 128), 1);
    phaseAtlas.beginFrame();
    phaseAtlas.appendText(text, font, QPointF(10.1, 10), Qt::white);
    phaseAtlas.appendText(text, font, QPointF(10.109, 10), Qt::white);
    phaseAtlas.appendText(text, font, QPointF(10.3, 10), Qt::white);
    QVector<EditorRhiTextureBatch> phaseBatches;
    phaseAtlas.populateTextureBatches(phaseBatches);
    QVERIFY2((phaseBatches.size() == 1 && phaseBatches.front().vertices.size() == 18),
             "Qt fixed-point phases must emit all requested atlas quads");
    if (phaseBatches.size() == 1 && phaseBatches.front().vertices.size() == 18) {
        const auto &vertices = phaseBatches.front().vertices;
        QVERIFY2((qFuzzyCompare(vertices[6].u, vertices[0].u) &&
                  qFuzzyCompare(vertices[6].v, vertices[0].v)),
                 "positions in the same Qt 26.6 bucket must reuse glyph coverage");
        QVERIFY2((!qFuzzyCompare(vertices[12].u, vertices[0].u)),
                 "distinct Qt fixed-point phases must use distinct glyph coverage");
        QVERIFY2((qFuzzyCompare(phaseAtlas.hitRate(), 1.0 / 3.0)),
                 "only equal Qt fixed-point phases may reuse the rasterized glyph block");
    }
}

void EditorRenderingTests::cameraRelativeAlignment() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas cameraAtlas(QSize(128, 128), 1);
    cameraAtlas.beginFrame();
    cameraAtlas.appendText(text, font, QPointF(20.4, 30.2), Qt::white, {}, 1.0, QPointF(10, 20));
    cameraAtlas.appendText(text, font, QPointF(21.4, 31.2), Qt::white, {}, 1.0, QPointF(11, 21));
    QVector<EditorRhiTextureBatch> cameraBatches;
    cameraAtlas.populateTextureBatches(cameraBatches);
    QVERIFY2((cameraBatches.size() == 1 && cameraBatches.front().vertices.size() == 12),
             "equal viewport phases must emit two atlas quads");
    if (cameraBatches.size() == 1 && cameraBatches.front().vertices.size() == 12) {
        const auto &vertices = cameraBatches.front().vertices;
        QVERIFY2((qFuzzyCompare(vertices[6].x - vertices[0].x, 1.0f) &&
                  qFuzzyCompare(vertices[6].y - vertices[0].y, 1.0f)),
                 "camera movement must preserve viewport-relative glyph alignment");
        QVERIFY2((qFuzzyCompare(cameraAtlas.hitRate(), 0.5)),
                 "equal viewport phases must reuse the rasterized glyph block");
    }
}

void EditorRenderingTests::windowRelativeAlignment() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas windowAtlas(QSize(128, 128), 1);
    windowAtlas.beginFrame();
    windowAtlas.appendText(text, font, QPointF(20.4, 30.2), Qt::white, {}, 1.0, QPointF(10, 20),
                           QPointF(0.5, 0));
    windowAtlas.appendText(text, font, QPointF(20.9, 30.2), Qt::white, {}, 1.0, QPointF(10, 20),
                           QPointF(0, 0));
    QVERIFY2((qFuzzyCompare(windowAtlas.hitRate(), 0.5)),
             "window-relative glyph positions must share coverage at the same device phase");
}

void EditorRenderingTests::drawOrderPreservesOcclusion() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas orderedAtlas(QSize(128, 128), 1);
    EditorRhiFrameData orderedFrame;
    orderedAtlas.beginFrame();
    orderedFrame.solidVertices.resize(6);
    const auto firstText = orderedAtlas.appendText(text, font, QPointF(0, 0), Qt::white, {}, 1.0);
    orderedFrame.drawList.appendTexture(firstText, orderedFrame.solidVertices.size());
    orderedFrame.solidVertices.resize(12);
    const auto secondText =
        orderedAtlas.appendText(distinctText, font, QPointF(0, 20), Qt::white, {}, 1.0);
    orderedFrame.drawList.appendTexture(secondText, orderedFrame.solidVertices.size());
    orderedFrame.drawList.finish(orderedFrame.solidVertices.size());
    const auto &commands = orderedFrame.drawList.commands;
    QVERIFY2((commands.size() == 4), "solid and text draws must preserve their append order");
    if (commands.size() == 4) {
        QVERIFY2((commands[0].type == EditorRhiDrawCommand::Type::Solid &&
                  commands[0].vertexOffset == 0 && commands[0].vertexCount == 6 &&
                  commands[1].type == EditorRhiDrawCommand::Type::Texture &&
                  commands[2].type == EditorRhiDrawCommand::Type::Solid &&
                  commands[2].vertexOffset == 6 && commands[2].vertexCount == 6 &&
                  commands[3].type == EditorRhiDrawCommand::Type::Texture),
                 "later solid geometry must be able to occlude earlier text");
    }
}

void EditorRenderingTests::blendColorsRemainDistinct() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas coloredAtlas(QSize(128, 128), 1);
    EditorRhiDrawList coloredDrawList;
    coloredAtlas.beginFrame();
    const auto whiteText = coloredAtlas.appendText(text, font, QPointF(0, 0), Qt::white, {}, 1.0);
    const auto blackText = coloredAtlas.appendText(text, font, QPointF(0, 20), Qt::black, {}, 1.0);
    coloredDrawList.appendTexture(whiteText, 0);
    coloredDrawList.appendTexture(blackText, 0);
    QVERIFY2((coloredDrawList.commands.size() == 2),
             "adjacent text draws with different blend colors must remain separate");
    if (coloredDrawList.commands.size() == 2) {
        QVERIFY2((coloredDrawList.commands[0].color == Qt::white &&
                  coloredDrawList.commands[1].color == Qt::black),
                 "text draw commands must preserve their blend colors");
    }
}

void EditorRenderingTests::currentFramePagesAreNotEvicted() {
    QFont font(QStringLiteral("Arial"));
    font.setPixelSize(12);
    const QFontMetricsF metrics(font);
    QString text;
    while (std::ceil(metrics.horizontalAdvance(text)) + 2 < 34)
        text.append(QLatin1Char('M'));
    const auto distinctText = text + QChar(0x200b);
    EditorGlyphAtlas saturatedAtlas(QSize(64, 64), 1);
    saturatedAtlas.beginFrame();
    qsizetype previousVertexCount = 0;
    QVector<EditorRhiTextureBatch> saturatedBatches;
    for (int i = 0; i < 100; ++i) {
        saturatedAtlas.appendText(QString::number(i), font, QPointF(0, i * 20), Qt::white);
        qsizetype vertexCount = 0;
        saturatedAtlas.populateTextureBatches(saturatedBatches);
        for (const auto &batch : saturatedBatches)
            vertexCount += batch.vertices.size();
        QVERIFY2((vertexCount >= previousVertexCount),
                 "an atlas page referenced by the current frame must not be evicted");
        previousVertexCount = vertexCount;
    }
}
