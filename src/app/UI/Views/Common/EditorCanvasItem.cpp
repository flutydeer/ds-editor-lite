#include "EditorCanvasItem.h"
#include "EditorScrollBars.h"
#include "EditorRhiGeometry.h"
#include "EditorCanvasRaster.h"

#include <QPainter>
#include <QQuickWindow>
#include <QDebug>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGMaterial>
#include <QSGRectangleNode>
#include <QSGTexture>
#include <QSGTransformNode>

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

namespace {
    using BatchType = EditorRhiDrawCommand::Type;

    constexpr int cornerSamples = 8;
    constexpr float maxSampledRadius = 16;

    QImage cornerCoverage(qreal radius, qreal halfPen, qreal scale) {
        const int inset = qCeil(radius + halfPen + 2);
        const int cell = inset * 3 + 4;
        QImage samples(cell * cornerSamples, cell * cornerSamples, QImage::Format_RGB32);
        samples.fill(Qt::black);
        samples.setDevicePixelRatio(scale);
        QPainter painter(&samples);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setCompositionMode(QPainter::CompositionMode_Plus);
        painter.setBrush(Qt::red);
        painter.setPen(halfPen > 0 ? QPen(Qt::green, 2 * halfPen / scale) : QPen(Qt::NoPen));
        for (int y = 0; y < cornerSamples; ++y) {
            for (int x = 0; x < cornerSamples; ++x) {
                const QPointF center(x * cell + inset + qreal(x) / cornerSamples,
                                     y * cell + inset + qreal(y) / cornerSamples);
                painter.drawRoundedRect(
                    {(center - QPointF(radius, radius)) / scale,
                     QSizeF(2 * inset + 1, 2 * inset + 1) / scale}, radius / scale, radius / scale);
            }
        }
        painter.end();
        // Each texel holds fill and stroke coverage of one device pixel at a
        // subpixel offset from the corner's centre. Integer translations reuse it.
        const int size = (inset + 1) * cornerSamples + 1;
        QImage table(size, size, QImage::Format_RGB32);
        const auto sample = [cell, inset](int i) {
            const int offset = i + cornerSamples / 2;
            return (offset % cornerSamples) * cell + inset + 1 - offset / cornerSamples;
        };
        for (int y = 0; y < size; ++y) {
            const auto *source = reinterpret_cast<const QRgb *>(samples.constScanLine(sample(y)));
            auto *target = reinterpret_cast<QRgb *>(table.scanLine(y));
            for (int x = 0; x < size; ++x)
                target[x] = source[sample(x)];
        }
        return table;
    }

    class CanvasMaterial final : public QSGMaterial {
    public:
        explicit CanvasMaterial(BatchType kind) : kind(kind) {
            setFlag(Blending);
            setFlag(RequiresFullMatrix);
        }

        QSGMaterialType *type() const override {
            static QSGMaterialType solid, glyph, roundedRect, bars;
            switch (kind) {
                case BatchType::Bars:
                    return &bars;
                case BatchType::Overlay:
                case BatchType::Solid:
                    return &solid;
                case BatchType::Texture:
                    return &glyph;
                case BatchType::RoundedRect:
                    return &roundedRect;
            }
            Q_UNREACHABLE();
        }
        QSGMaterialShader *createShader(QSGRendererInterface::RenderMode) const override;
        int compare(const QSGMaterial *other) const override {
            const auto *rhs = static_cast<const CanvasMaterial *>(other);
            if (texture != rhs->texture)
                return std::less<QSGTexture *>{}(texture.get(), rhs->texture.get()) ? -1 : 1;
            const quint64 a = color.rgba64(), b = rhs->color.rgba64();
            return a == b ? 0 : (a < b ? -1 : 1);
        }

        const BatchType kind;
        std::shared_ptr<QSGTexture> texture;
        QColor color;
        QVector4D cornerParameters;
    };

    class CanvasShader final : public QSGMaterialShader {
    public:
        explicit CanvasShader(BatchType kind) {
            QString path;
            switch (kind) {
                case BatchType::Bars:
                case BatchType::Overlay:
                case BatchType::Solid:
                    path = QStringLiteral(":/editor_rhi/solid");
                    break;
                case BatchType::Texture:
                    path = QStringLiteral(":/editor_rhi/texture");
                    break;
                case BatchType::RoundedRect:
                    path = QStringLiteral(":/editor_rhi/roundedrect");
                    break;
            }
            setShaderFileName(VertexStage, path + QStringLiteral(".vert.qsb"));
            setShaderFileName(FragmentStage, path + QStringLiteral(".frag.qsb"));
            setFlag(UpdatesGraphicsPipelineState, kind == BatchType::Texture);
        }
        bool updateUniformData(RenderState &state, QSGMaterial *value, QSGMaterial *) override {
            auto *bytes = state.uniformData()->data();
            if (state.isMatrixDirty())
                std::memcpy(bytes, state.combinedMatrix().constData(), 64);
            if (state.isOpacityDirty()) {
                const float opacity = state.opacity();
                std::memcpy(bytes + 64, &opacity, sizeof(opacity));
            }
            const auto *material = static_cast<CanvasMaterial *>(value);
            static_assert(sizeof(QVector4D) == 4 * sizeof(float));
            if (material->kind == BatchType::RoundedRect &&
                std::memcmp(bytes + 80, &material->cornerParameters, sizeof(QVector4D))) {
                std::memcpy(bytes + 80, &material->cornerParameters, sizeof(QVector4D));
                return true;
            }
            return state.isMatrixDirty() || state.isOpacityDirty();
        }
        void updateSampledImage(RenderState &state, int binding, QSGTexture **texture,
                                QSGMaterial *material, QSGMaterial *) override {
            if (binding == 1) {
                *texture = static_cast<CanvasMaterial *>(material)->texture.get();
                if (*texture)
                    (*texture)->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
            }
        }
        bool updateGraphicsPipelineState(RenderState &, GraphicsPipelineState *state,
                                         QSGMaterial *material, QSGMaterial *) override {
            // The glyph atlas stores per-channel coverage. Preserve the destination
            // alpha while blending the text color separately for each RGB channel.
            state->blendEnable = true;
            state->srcColor = GraphicsPipelineState::ConstantColor;
            state->dstColor = GraphicsPipelineState::OneMinusSrcColor;
            state->colorWrite = GraphicsPipelineState::R | GraphicsPipelineState::G |
                                GraphicsPipelineState::B;
            state->blendConstant = static_cast<CanvasMaterial *>(material)->color;
            return true;
        }
    };

    QSGMaterialShader *CanvasMaterial::createShader(QSGRendererInterface::RenderMode) const {
        return new CanvasShader(kind);
    }

    struct BarVertex {
        float x, y;
        quint8 r, g, b, a;
        float coverage;
    };

    const QSGGeometry::AttributeSet &attributes(BatchType type) {
        using Attribute = QSGGeometry::Attribute;
        static const Attribute solid[] = {Attribute::create(0, 2, QSGGeometry::FloatType, true),
                                          Attribute::create(1, 4, QSGGeometry::FloatType),
                                          Attribute::create(2, 1, QSGGeometry::FloatType)};
        static const Attribute glyph[] = {Attribute::create(0, 2, QSGGeometry::FloatType, true),
                                          Attribute::create(1, 2, QSGGeometry::FloatType),
                                          Attribute::create(2, 4, QSGGeometry::FloatType)};
        static const QSGGeometry::AttributeSet solids{3, sizeof(EditorRhiSolidVertex), solid};
        static const Attribute bar[] = {Attribute::create(0, 2, QSGGeometry::FloatType, true),
                                        Attribute::create(1, 4, QSGGeometry::UnsignedByteType),
                                        Attribute::create(2, 1, QSGGeometry::FloatType)};
        static const QSGGeometry::AttributeSet bars{3, sizeof(BarVertex), bar};
        static const QSGGeometry::AttributeSet glyphs{3, sizeof(EditorRhiTextVertex), glyph};
        static const Attribute rounded[] = {Attribute::create(0, 2, QSGGeometry::FloatType, true),
                                            Attribute::create(1, 2, QSGGeometry::FloatType),
                                            Attribute::create(2, 4, QSGGeometry::FloatType),
                                            Attribute::create(3, 4, QSGGeometry::FloatType),
                                            Attribute::create(4, 4, QSGGeometry::FloatType)};
        static const QSGGeometry::AttributeSet rects{5, sizeof(EditorRoundedRectVertex), rounded};
        switch (type) {
            case BatchType::Bars:
                return bars;
            case BatchType::Overlay:
            case BatchType::Solid:
                return solids;
            case BatchType::Texture:
                return glyphs;
            case BatchType::RoundedRect:
                return rects;
        }
        Q_UNREACHABLE();
    }

    class BatchNode final : public QSGGeometryNode {
    public:
        explicit BatchNode(BatchType type) : vertices(attributes(type), 0), paint(type) {
            vertices.setDrawingMode(QSGGeometry::DrawTriangles);
            vertices.setVertexDataPattern(QSGGeometry::DynamicPattern);
            setGeometry(&vertices);
            setMaterial(&paint);
        }
        void resize(int count) {
            if (count > capacity) {
                capacity = std::max(count, capacity + capacity / 2);
                vertices.allocate(capacity);
            }
            vertices.setVertexCount(count);
            vertices.markVertexDataDirty();
            markDirty(DirtyGeometry);
        }
        void setVertices(const void *data, int count) {
            resize(count);
            std::memcpy(vertices.vertexData(), data, size_t(count) * vertices.sizeOfVertex());
        }

        void setBars(const QVector<EditorRhiBar> &bars, quint64 revision) {
            if (revision && generation == revision)
                return;
            generation = revision;
            resize(int(bars.size()) * 6);
            auto *dst = static_cast<BarVertex *>(vertices.vertexData());
            for (const auto &bar : bars) {
                // The solid shader applies coverage after tinting. Keep opacity
                // in that float channel to avoid rounding it to eight bits.
                const auto color = bar.color;
                const auto vertex = [color](float x, float y) {
                    return BarVertex{x, y, color.red8(), color.green8(), color.blue8(), 255,
                                     color.alpha() / 65535.0f};
                };
                dst[0] = dst[3] = vertex(bar.left, bar.top);
                dst[1] = vertex(bar.right, bar.top);
                dst[2] = dst[4] = vertex(bar.right, bar.bottom);
                dst[5] = vertex(bar.left, bar.bottom);
                dst += 6;
            }
        }

        QSGGeometry vertices;
        CanvasMaterial paint;
        int capacity = 0;
        quint64 generation = 0;
    };

    struct TexturePage {
        quint64 generation = 0;
        std::shared_ptr<QSGTexture> texture;
    };

    class CanvasNode final : public QSGNode {
    public:
        explicit CanvasNode(QQuickWindow *window)
            : background(window->createRectangleNode()),
              software(window->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
            appendChildNode(background);
            appendChildNode(physicalLayer);
            physicalLayer->appendChildNode(content);
            physicalLayer->appendChildNode(playhead);
        }

        void setPixelScale(const QSize &logicalSize, qreal dpr) {
            // Qt projects the rounded physical target onto an integer logical viewport.
            const auto pixels = logicalSize * dpr;
            if (pixels.isEmpty())
                return;
            QMatrix4x4 scale;
            if (software) {
                // The raster paint device applies its DPR directly to logical coordinates.
                scale.scale(1.0 / dpr, 1.0 / dpr);
            } else {
                scale.scale(qreal(logicalSize.width()) / pixels.width(),
                            qreal(logicalSize.height()) / pixels.height());
            }
            if (physicalLayer->matrix() != scale)
                physicalLayer->setMatrix(scale);
        }

        void setScene(QQuickWindow *window, const EditorRhiFrameData &frame, const QSize &size) {
            if (software) {
                const auto image = rasterizeEditorCanvas(frame, size);
                auto *texture = image.isNull() ? nullptr : window->createTextureFromImage(image);
                if (!texture) {
                    delete rasterNode;
                    rasterNode = nullptr;
                    background->setColor(frame.clearColor);
                    return;
                }
                if (!rasterNode) {
                    rasterNode = window->createImageNode();
                    rasterNode->setOwnsTexture(true);
                }
                rasterNode->setTexture(texture);
                rasterNode->setRect(QRectF(QPointF(), size));
                if (!rasterNode->parent())
                    physicalLayer->insertChildNodeBefore(rasterNode, playhead);
                background->setColor(Qt::transparent);
                return;
            }
            background->setColor(frame.clearColor);
            QMatrix4x4 transform;
            transform.translate(-frame.physicalCameraOffset.x(), -frame.physicalCameraOffset.y());
            content->setMatrix(transform);
            if (!frame.roundedRects.isEmpty())
                updateCornerCoverage(window, frame.roundedRects);

            QHash<int, TexturePage> currentPages;
            QHash<int, const EditorRhiTextureBatch *> batches;
            for (const auto &batch : frame.textureBatches) {
                auto page = pages.value(batch.pageId);
                if (!page.texture || page.generation != batch.generation) {
                    page.texture.reset(window->createTextureFromImage(batch.image));
                    if (!page.texture)
                        continue;
                    page.texture->setFiltering(QSGTexture::Linear);
                    page.generation = batch.generation;
                }
                currentPages.insert(batch.pageId, page);
                batches.insert(batch.pageId, &batch);
            }
            pages = std::move(currentPages);

            overlay = nullptr;
            auto *next = content->firstChild();
            const auto draw = [&](const EditorRhiDrawCommand &command) {
                if (command.vertexCount <= 0 && command.type != BatchType::Overlay)
                    return;
                const void *data = nullptr;
                if (command.type == BatchType::Solid) {
                    data = frame.solidVertices.constData() + command.vertexOffset;
                } else if (command.type == BatchType::RoundedRect) {
                    data = frame.roundedRects.constData() + command.vertexOffset;
                } else if (command.type == BatchType::Texture) {
                    const auto *batch = batches.value(command.pageId);
                    if (!batch)
                        return;
                    data = batch->vertices.constData() + command.vertexOffset;
                }

                auto *node = static_cast<BatchNode *>(next);
                if (node && node->paint.kind == command.type) {
                    next = next->nextSibling();
                } else {
                    node = new BatchNode(command.type);
                    if (next)
                        content->insertChildNodeBefore(node, next);
                    else
                        content->appendChildNode(node);
                }
                if (command.type == BatchType::Texture) {
                    node->paint.texture = pages.value(command.pageId).texture;
                    node->paint.color = command.color;
                    node->markDirty(DirtyMaterial);
                } else if (command.type == BatchType::RoundedRect &&
                           node->paint.texture != cornerTexture) {
                    node->paint.texture = cornerTexture;
                    node->paint.cornerParameters = cornerParams;
                    node->markDirty(DirtyMaterial);
                }
                if (command.type == BatchType::Overlay)
                    overlay = node;
                else if (command.type == BatchType::Bars)
                    node->setBars(frame.bars, frame.barGeneration);
                else
                    node->setVertices(data, int(command.vertexCount));
            };
            if (frame.drawList.commands.isEmpty()) {
                draw({BatchType::Solid, -1, 0, frame.solidVertices.size(), {}});
            } else {
                for (const auto &command : frame.drawList.commands)
                    draw(command);
            }
            while (next) {
                auto *unused = next;
                next = next->nextSibling();
                delete unused;
            }
        }

        void setPlayhead(QQuickWindow *window, const QVector<EditorRhiOverlayRect> &rects) {
            auto *next = playhead->firstChild();
            for (const auto &overlay : rects) {
                auto *node = static_cast<QSGRectangleNode *>(next);
                if (node) {
                    next = node->nextSibling();
                } else {
                    node = window->createRectangleNode();
                    playhead->appendChildNode(node);
                }
                node->setRect(overlay.physicalViewportRect);
                auto color = overlay.color;
                color.setAlphaF(std::clamp(color.alphaF() * overlay.coverage, 0.0f, 1.0f));
                node->setColor(color);
            }
            while (next) {
                auto *unused = next;
                next = next->nextSibling();
                delete unused;
            }
        }

        QSGRectangleNode *background;
        QSGTransformNode *physicalLayer = new QSGTransformNode;
        QSGTransformNode *content = new QSGTransformNode;
        QSGNode *playhead = new QSGNode;
        BatchNode *overlay = nullptr;
        QSGImageNode *rasterNode = nullptr;
        const bool software;
        QHash<int, TexturePage> pages;
        quint64 revision = 0;
        quint64 overlayRevision = 0;

    private:
        void updateCornerCoverage(QQuickWindow *window,
                                  const QVector<EditorRoundedRectVertex> &vertices) {
            const auto scale = qreal(float(window->effectiveDevicePixelRatio()));
            // Sample one recurring style. Small notes whose opposite corners touch
            // use the shader's area integral without changing this texture.
            for (qsizetype i = 0; i < vertices.size(); i += 6) {
                const auto &shape = vertices[i];
                if (shape.radius <= 0 || shape.radius > maxSampledRadius ||
                    shape.halfPenWidth > maxSampledRadius ||
                    std::min(shape.halfWidth, shape.halfHeight) - shape.radius <= 0.5f)
                    continue;
                if (cornerScale == scale && cornerParams.x() == shape.radius &&
                    cornerParams.y() == shape.halfPenWidth && cornerTexture)
                    return;
                const auto table = cornerCoverage(shape.radius, shape.halfPenWidth, scale);
                cornerTexture.reset(window->createTextureFromImage(table));
                if (cornerTexture) {
                    cornerTexture->setFiltering(QSGTexture::Linear);
                    cornerParams = {shape.radius, shape.halfPenWidth, cornerSamples,
                                    1.0f / table.width()};
                    cornerScale = scale;
                    return;
                }
                break;
            }
            if (!cornerTexture) {
                // A sampled image binding must be valid even for an analytical draw.
                QImage empty(1, 1, QImage::Format_RGB32);
                empty.fill(Qt::black);
                cornerTexture.reset(window->createTextureFromImage(empty));
                cornerParams = {};
                cornerScale = 0;
            }
        }

        std::shared_ptr<QSGTexture> cornerTexture;
        QVector4D cornerParams;
        qreal cornerScale = 0;
    };
}

EditorCanvasItem::EditorCanvasItem(QQuickItem *parent)
    : QQuickItem(parent), m_font(QGuiApplication::font()) {
    setFlag(ItemHasContents);
    setClip(true);
    watchRenderWindow(window());
    requestFrame();
}

EditorCanvasItem::~EditorCanvasItem() {
    disconnect(m_frameConnection);
    disconnect(m_errorConnection);
}

void EditorCanvasItem::setDiagnosticsTag(QString tag) {
    m_diagnosticsTag = std::move(tag);
}

void EditorCanvasItem::setDiagnosticsEnabled(bool enabled) {
    m_diagnosticsEnabled = enabled;
    setPreparationTimingEnabled(enabled);
    if (!enabled) {
        m_lastFrame.invalidate();
        m_frameIntervals.clear();
        m_framePreparation.clear();
    }
}

void EditorCanvasItem::watchRenderWindow(QQuickWindow *surface) {
    disconnect(m_frameConnection);
    disconnect(m_errorConnection);
    m_lastFrame.invalidate();
    if (!surface)
        return;
    // The software adaptation completes after rendering without starting an RHI frame.
    const bool software =
        surface->rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
    const auto frameEnd = software ? &QQuickWindow::afterRendering : &QQuickWindow::afterFrameEnd;
    m_frameConnection = connect(surface, frameEnd, this, [this, surface] {
        if (surface != window())
            return;
        if (surface->rendererInterface()->graphicsApi() == QSGRendererInterface::Null) {
            reportBackendFailure(QStringLiteral("The scene graph has no drawing surface"));
            return;
        }
        recordFrameTiming();
        emit frameSubmitted();
    });
    m_errorConnection = connect(
        surface, &QQuickWindow::sceneGraphError, this,
        [this, surface](QQuickWindow::SceneGraphError, const QString &reason) {
            if (surface == window())
                reportBackendFailure(reason);
        });
}

void EditorCanvasItem::recordFrameTiming() {
    if (!m_diagnosticsEnabled)
        return;
    if (m_lastFrame.isValid()) {
        const double interval = m_lastFrame.nsecsElapsed() / 1.0e6;
        if (interval < 500.0) {
            m_frameIntervals.append(interval);
            m_framePreparation.append(preparationTimeMs());
        }
    }
    m_lastFrame.start();
    if (m_frameIntervals.size() < 120)
        return;
    std::sort(m_frameIntervals.begin(), m_frameIntervals.end());
    std::sort(m_framePreparation.begin(), m_framePreparation.end());
    qInfo().noquote() << QStringLiteral("[%1Stats] intervalMs p50=%2 p95=%3 p99=%4 prepareMs p95=%5")
                             .arg(m_diagnosticsTag)
                             .arg(m_frameIntervals.at(59), 0, 'f', 2)
                             .arg(m_frameIntervals.at(113), 0, 'f', 2)
                             .arg(m_frameIntervals.at(118), 0, 'f', 2)
                             .arg(m_framePreparation.at(113), 0, 'f', 2);
    m_frameIntervals.clear();
    m_framePreparation.clear();
}

void EditorCanvasItem::reportBackendFailure(const QString &reason) {
    if (m_failureRequested)
        return;
    m_failureRequested = true;
    qCritical().noquote() << QStringLiteral("[%1] %2").arg(m_diagnosticsTag, reason);
    QMetaObject::invokeMethod(this, [this, reason] { emit backendFailed(reason); },
                              Qt::QueuedConnection);
}

void EditorCanvasItem::requestSnapshot() {
    m_snapshotDirty = true;
    requestFrame();
}

void EditorCanvasItem::setCanvasFont(const QFont &font) {
    if (m_font != font) {
        m_font = font;
        requestSnapshot();
    }
}

EditorScrollBars &EditorCanvasItem::createScrollBars() {
    m_scrollBars = new EditorScrollBars(*this);
    return *m_scrollBars;
}

bool EditorCanvasItem::routesScrollBarEvent(QEvent *event) const {
    return m_scrollBars && m_scrollBars->routesPointerEvent(event);
}

bool EditorCanvasItem::handleScrollBarEvent(QEvent *event) const {
    return m_scrollBars && m_scrollBars->handleDirectEvent(event);
}

qreal EditorCanvasItem::deviceScale() const {
    // The scene graph places vertices at float precision. Discard scale-factor
    // multiplication noise before selecting physical pixel columns or glyph phases.
    return window() ? qreal(float(window()->effectiveDevicePixelRatio())) : 1.0;
}

QPointF EditorCanvasItem::physicalWindowOffset() const {
    return mapToScene(QPointF()) * deviceScale();
}

EditorCanvasItem::RasterCoordinates EditorCanvasItem::rasterCoordinates(QPointF camera) const {
    const auto origin = physicalWindowOffset();
    const auto pixels = QPointF(origin.toPoint());
    // Sample raster content on the native window's pixel grid.
    return {pixels, camera + pixels - origin, camera};
}

QSize EditorCanvasItem::physicalViewportSize() const {
    return (size() * deviceScale()).toSize();
}

void EditorCanvasItem::appendPlayhead(QVector<EditorRhiOverlayRect> &rects, qreal viewportX,
                                      const QColor &color) const {
    const auto scale = deviceScale();
    const auto raster = rasterCoordinates();
    const auto center = viewportX * scale - raster.rasterCamera.x();
    EditorRhiGeometry::appendAntialiasedVerticalOverlay(
        rects, center, 0.0, physicalViewportSize().height(), scale, color,
        raster.sceneGraphCamera.x() - raster.rasterCamera.x());
}

void EditorCanvasItem::appendPreviousPlayhead(QVector<EditorRhiSolidVertex> &vertices,
                                               qreal physicalSceneX, QPointF physicalScroll,
                                               const QColor &color) {
    const auto viewport = physicalViewportSize();
    const auto dpr = deviceScale();
    const auto raster = rasterCoordinates(physicalScroll).rasterCamera;
    const auto x = physicalSceneX - raster.x();
    if (viewport.isEmpty() || x + dpr < 0 || x - dpr > viewport.width() || color.alpha() == 0)
        return;
    const auto left = qFloor(x - dpr * 0.5);
    const auto center = x - left;
    const auto top = physicalScroll.y() - raster.y();
    auto &stroke = m_previousStroke;
    if (stroke.center != center || stroke.top != top || stroke.logicalHeight != height() ||
        stroke.pixelHeight != viewport.height() || stroke.dpr != dpr) {
        stroke.center = center;
        stroke.top = top;
        stroke.logicalHeight = height();
        stroke.pixelHeight = viewport.height();
        stroke.dpr = dpr;
        stroke.runs.clear();
        // Qt uses different cap and dash coverage for single-device-pixel pens.
        // Cache the narrow stroke independently of its viewport position and color.
        QImage mask(qCeil(center + dpr * 0.5), stroke.pixelHeight, QImage::Format_Alpha8);
        mask.fill(0);
        {
            QPainter painter(&mask);
            painter.scale(dpr, dpr);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(Qt::white, 1, Qt::DashLine));
            painter.drawLine(QLineF(center / dpr, top / dpr, center / dpr, height() + top / dpr));
        }
        for (int column = 0; column < mask.width(); ++column) {
            int start = 0;
            for (int end = 1; end <= mask.height(); ++end) {
                const auto alpha = mask.constScanLine(start)[column];
                if (end < mask.height() && mask.constScanLine(end)[column] == alpha)
                    continue;
                if (alpha)
                    stroke.runs.append({QRect(column, start, 1, end - start), alpha / 255.0f});
                start = end;
            }
        }
    }
    const auto position = QPointF(left, 0) + raster;
    for (const auto &[rect, coverage] : std::as_const(stroke.runs))
        EditorRhiGeometry::appendRect(vertices, QRectF(rect).translated(position), color, coverage);
}

void EditorCanvasItem::ensureSnapshot() {
    if (m_snapshotDirty) {
        m_snapshotDirty = false;
        rebuildSnapshot(m_frame);
        ++m_revision;
        m_overlayDirty = true;
    }
    if (m_overlayDirty) {
        m_overlayDirty = false;
        m_frame.overlayVertices.clear();
        rebuildSceneOverlay(m_frame.overlayVertices);
        ++m_overlayRevision;
    }
}

void EditorCanvasItem::requestSceneOverlay() {
    m_overlayDirty = true;
    requestFrame();
}

void EditorCanvasItem::requestFrame() {
    polish();
    update();
}

void EditorCanvasItem::updatePolish() {
    QElapsedTimer timer;
    if (m_measurePreparation)
        timer.start();
    if (window())
        m_dpr = deviceScale();
    ensureSnapshot();
    m_playhead.clear();
    appendPlaybackOverlay(m_playhead);
    if (m_measurePreparation)
        m_preparationMs = timer.nsecsElapsed() / 1.0e6;
}

QSGNode *EditorCanvasItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) {
    auto *node = static_cast<CanvasNode *>(oldNode);
    if (!node)
        node = new CanvasNode(window());
    if (node->background->rect() != boundingRect())
        node->background->setRect(boundingRect());
    node->setPixelScale(window()->size(), m_dpr);
    const bool overlayChanged = node->overlayRevision != m_overlayRevision;
    if (node->revision != m_revision || (node->software && overlayChanged)) {
        node->setScene(window(), m_frame, physicalViewportSize());
        node->revision = m_revision;
    }
    if (overlayChanged && node->overlay) {
        const auto &vertices = m_frame.overlayVertices;
        if (vertices.isEmpty())
            node->overlay->resize(0);
        else
            node->overlay->setVertices(vertices.constData(), int(vertices.size()));
    }
    node->overlayRevision = m_overlayRevision;
    node->setPlayhead(window(), m_playhead);
    return node;
}

void EditorCanvasItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange)
        watchRenderWindow(data.window);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged ||
        change == ItemTransformHasChanged)
        requestSnapshot();
}

void EditorCanvasItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        requestSnapshot();
}
