#include "EditorCanvasItem.h"
#include "EditorRhiGeometry.h"

#include <QQuickWindow>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGRectangleNode>
#include <QSGTexture>
#include <QSGTransformNode>

#include <algorithm>
#include <cstring>
#include <memory>

namespace {
    using BatchType = EditorRhiDrawCommand::Type;

    class CanvasMaterial final : public QSGMaterial {
    public:
        explicit CanvasMaterial(BatchType kind) : kind(kind) {
            setFlag(Blending);
            setFlag(RequiresFullMatrix);
        }

        QSGMaterialType *type() const override {
            static QSGMaterialType solid, glyph, roundedRect;
            switch (kind) {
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
    };

    class CanvasShader final : public QSGMaterialShader {
    public:
        explicit CanvasShader(BatchType kind) {
            QString path;
            switch (kind) {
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
        bool updateUniformData(RenderState &state, QSGMaterial *, QSGMaterial *) override {
            auto *bytes = state.uniformData()->data();
            if (state.isMatrixDirty())
                std::memcpy(bytes, state.combinedMatrix().constData(), 64);
            if (state.isOpacityDirty()) {
                const float opacity = state.opacity();
                std::memcpy(bytes + 64, &opacity, sizeof(opacity));
            }
            return state.isMatrixDirty() || state.isOpacityDirty();
        }
        void updateSampledImage(RenderState &state, int binding, QSGTexture **texture,
                                QSGMaterial *material, QSGMaterial *) override {
            if (binding == 1) {
                *texture = static_cast<CanvasMaterial *>(material)->texture.get();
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

    const QSGGeometry::AttributeSet &attributes(BatchType type) {
        using Attribute = QSGGeometry::Attribute;
        static const Attribute solid[] = {Attribute::create(0, 2, QSGGeometry::FloatType, true),
                                          Attribute::create(1, 4, QSGGeometry::FloatType),
                                          Attribute::create(2, 1, QSGGeometry::FloatType)};
        static const Attribute glyph[] = {Attribute::create(0, 2, QSGGeometry::FloatType, true),
                                          Attribute::create(1, 2, QSGGeometry::FloatType),
                                          Attribute::create(2, 4, QSGGeometry::FloatType)};
        static const QSGGeometry::AttributeSet solids{3, sizeof(EditorRhiSolidVertex), solid};
        static const QSGGeometry::AttributeSet glyphs{3, sizeof(EditorRhiTextVertex), glyph};
        static const Attribute rounded[] = {Attribute::create(0, 2, QSGGeometry::FloatType, true),
                                            Attribute::create(1, 2, QSGGeometry::FloatType),
                                            Attribute::create(2, 4, QSGGeometry::FloatType),
                                            Attribute::create(3, 4, QSGGeometry::FloatType),
                                            Attribute::create(4, 4, QSGGeometry::FloatType)};
        static const QSGGeometry::AttributeSet rects{5, sizeof(EditorRoundedRectVertex), rounded};
        switch (type) {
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
        void setVertices(const void *data, int count) {
            if (count > capacity) {
                capacity = std::max(count, capacity + capacity / 2);
                vertices.allocate(capacity);
            }
            vertices.setVertexCount(count);
            std::memcpy(vertices.vertexData(), data, size_t(count) * vertices.sizeOfVertex());
            vertices.markVertexDataDirty();
            markDirty(DirtyGeometry);
        }

        QSGGeometry vertices;
        CanvasMaterial paint;
        int capacity = 0;
    };

    struct TexturePage {
        quint64 generation = 0;
        std::shared_ptr<QSGTexture> texture;
    };

    class CanvasNode final : public QSGNode {
    public:
        explicit CanvasNode(QQuickWindow *window) : background(window->createRectangleNode()) {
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
            scale.scale(qreal(logicalSize.width()) / pixels.width(),
                        qreal(logicalSize.height()) / pixels.height());
            if (physicalLayer->matrix() != scale)
                physicalLayer->setMatrix(scale);
        }

        void setScene(QQuickWindow *window, const EditorRhiFrameData &frame) {
            background->setColor(frame.clearColor);
            QMatrix4x4 transform;
            transform.translate(-frame.physicalCameraOffset.x(), -frame.physicalCameraOffset.y());
            content->setMatrix(transform);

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

            auto *next = content->firstChild();
            const auto draw = [&](const EditorRhiDrawCommand &command) {
                if (command.vertexCount <= 0)
                    return;
                const void *data;
                if (command.type == BatchType::Solid) {
                    data = frame.solidVertices.constData() + command.vertexOffset;
                } else if (command.type == BatchType::RoundedRect) {
                    data = frame.roundedRects.constData() + command.vertexOffset;
                } else {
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
                }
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
        QHash<int, TexturePage> pages;
        quint64 revision = 0;
    };
}

EditorCanvasItem::EditorCanvasItem(QQuickItem *parent)
    : QQuickItem(parent), m_font(QGuiApplication::font()) {
    setFlag(ItemHasContents);
    setClip(true);
    requestFrame();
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

void EditorCanvasItem::setRasterOrigin(const QPointF &origin) {
    if (m_hostOrigin != origin) {
        m_hostOrigin = origin;
        requestSnapshot();
    }
}

qreal EditorCanvasItem::deviceScale() const {
    // The scene graph places vertices at float precision. Discard scale-factor
    // multiplication noise before selecting physical pixel columns or glyph phases.
    return window() ? qreal(float(window()->effectiveDevicePixelRatio())) : 1.0;
}

QPointF EditorCanvasItem::physicalWindowOffset() const {
    return (m_hostOrigin + mapToScene(QPointF())) * deviceScale();
}

EditorCanvasItem::RasterCoordinates EditorCanvasItem::rasterCoordinates(QPointF camera) const {
    const auto origin = physicalWindowOffset();
    const auto pixels = QPointF(origin.toPoint());
    const auto host = m_hostOrigin * deviceScale();
    // Sample on the client pixel grid. Only the embedded host is rounded again
    // when its texture is composed into the top-level window.
    return {pixels, camera + pixels - origin, camera + QPointF(host.toPoint()) - host};
}

QSize EditorCanvasItem::physicalViewportSize() const {
    return (size() * deviceScale()).toSize();
}

void EditorCanvasItem::appendPlayhead(QVector<EditorRhiOverlayRect> &rects, qreal viewportX,
                                      const QColor &color) const {
    const auto scale = deviceScale();
    const auto host = m_hostOrigin.x() * scale;
    const auto scene = mapToScene({}).x() * scale;
    // The host texture is presented at a rounded pixel. Inside a Quick window, item
    // coordinates retain their fractional origin until the scene graph draws them.
    const auto center = host + scene + viewportX * scale;
    EditorRhiGeometry::appendAntialiasedVerticalOverlay(
        rects, center, 0.0, physicalViewportSize().height(), scale, color, qRound(host) + scene);
}

void EditorCanvasItem::ensureSnapshot() {
    if (m_snapshotDirty) {
        m_snapshotDirty = false;
        rebuildSnapshot(m_frame);
        ++m_revision;
    }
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
    m_overlay.clear();
    appendPlaybackOverlay(m_overlay);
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
    if (node->revision != m_revision) {
        node->setScene(window(), m_frame);
        node->revision = m_revision;
    }
    node->setPlayhead(window(), m_overlay);
    return node;
}

void EditorCanvasItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged ||
        change == ItemTransformHasChanged)
        requestSnapshot();
    else if (change == ItemTransformHasChanged)
        requestFrame();
}

void EditorCanvasItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        requestSnapshot();
}
