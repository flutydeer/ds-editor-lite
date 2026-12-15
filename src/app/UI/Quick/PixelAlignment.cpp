#include "PixelAlignment.h"

#include <QPainter>
#include <QQuickWindow>
#include <QSGRenderNode>
#include <QSGSimpleRectNode>
#include <QSGTransformNode>
#include <rhi/qrhi.h>

namespace {
    qreal pixelRatio(const QQuickItem &item) {
        if (!item.window())
            return 1;
        // Match the scene graph's precision. Near integer ratios can otherwise
        // select a different font or dash rasterization path.
        const float scale = float(item.window()->effectiveDevicePixelRatio());
        const int whole = qRound(scale);
        return qFuzzyCompare(scale, float(whole)) ? whole : scale;
    }

    QPointF roundedPixelPosition(const QPointF &position) {
        // Match scene graph precision before rounding. Mapping a snapped parent
        // back to pixels can put one of two half-pixel edges just below the tie.
        return QPointF(qRound(float(position.x())), qRound(float(position.y())));
    }

    QPointF alignedOriginOffset(const QQuickItem &item) {
        if (!item.window())
            return {};
        const auto dpr = pixelRatio(item);
        const auto origin = item.mapToScene({}) * dpr;
        return (roundedPixelPosition(origin) - origin) / dpr;
    }

    // Snap adjacent surfaces and their clips to the same boundary. At half a
    // pixel, rounding a projected scissor can otherwise depend on window size.
    QRectF alignedRect(const QQuickItem &item, const QRectF &rect, Qt::Edge edge = {}) {
        if (!item.window() || rect.isEmpty())
            return rect;
        const auto dpr = pixelRatio(item);
        const auto origin = item.mapToScene({}) * dpr;
        QPointF start = roundedPixelPosition(origin + rect.topLeft() * dpr);
        QPointF end = roundedPixelPosition(origin + rect.bottomRight() * dpr);
        // For a divider, keep its thickness independent of its position.
        if (edge == Qt::TopEdge)
            end.setY(start.y() + qRound(rect.height() * dpr));
        else if (edge == Qt::BottomEdge)
            start.setY(end.y() - qRound(rect.height() * dpr));
        else if (edge == Qt::LeftEdge)
            end.setX(start.x() + qRound(rect.width() * dpr));
        else if (edge == Qt::RightEdge)
            start.setX(end.x() - qRound(rect.width() * dpr));
        return {(start - origin) / dpr, (end - origin) / dpr};
    }

    // At fractional DPR, software clipping truncates the backing store's logical size
    // and opaque items can occlude the clear even at partially covered edge pixels.
    // Clear the entire opaque root before drawing either kind of edge.
    class SoftwareWindowBackground final : public QSGRenderNode {
    public:
        void sync(QQuickWindow *window, const QRectF &bounds) {
            m_window = window;
            m_bounds = bounds;
            m_color = window->color();
            markDirty(DirtyGeometry | DirtyMaterial);
        }

        QRectF rect() const override {
            return m_bounds;
        }

        RenderingFlags flags() const override {
            return BoundedRectRendering | OpaqueRendering;
        }

        void render(const RenderState *) override {
            auto *painter = static_cast<QPainter *>(m_window->rendererInterface()->getResource(
                m_window, QSGRendererInterface::PainterResource));
            if (!painter)
                return;
            painter->setRenderHint(QPainter::Antialiasing, false);
            painter->setCompositionMode(QPainter::CompositionMode_Source);
            painter->fillRect(m_bounds, m_color);
        }

    private:
        QQuickWindow *m_window = nullptr;
        QRectF m_bounds;
        QColor m_color;
    };
}

ScreenRoot::ScreenRoot(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
}

void ScreenRoot::geometryChange(const QRectF &geometry, const QRectF &previous) {
    QQuickItem::geometryChange(geometry, previous);
    if (geometry.size() != previous.size())
        update();
}

void ScreenRoot::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange) {
        disconnect(m_backgroundChanged);
        if (data.window)
            m_backgroundChanged =
                connect(data.window, &QQuickWindow::colorChanged, this, &QQuickItem::update);
    }
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange)
        update();
}

QSGNode *ScreenRoot::updatePaintNode(QSGNode *node, UpdatePaintNodeData *data) {
    // Quick projects an integer logical viewport onto the rounded swapchain size.
    // Cancel that extra stretch for the whole scene without moving input coordinates.
    QMatrix4x4 matrix;
    const auto *swapChain = window()->swapChain();
    const auto pixels = swapChain ? swapChain->currentPixelSize() : QSize();
    if (!pixels.isEmpty()) {
        const auto dpr = window()->effectiveDevicePixelRatio();
        const auto viewport = pixels / dpr;
        matrix.scale(viewport.width() * dpr / pixels.width(),
                     viewport.height() * dpr / pixels.height());
    }
    if (data->transformNode->matrix() != matrix)
        data->transformNode->setMatrix(matrix);

    const auto scale = pixelRatio(*this);
    if (window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software &&
        window()->color().alpha() == 255 && scale != qRound(scale)) {
        auto *background = node ? static_cast<SoftwareWindowBackground *>(node)
                                : new SoftwareWindowBackground;
        background->sync(window(), boundingRect());
        return background;
    }
    delete node;
    return nullptr;
}

PixelAlignedItem::PixelAlignedItem(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemObservesViewport);
}

QRectF PixelAlignedItem::clipRect() const {
    // Ancestors already clip their children. The window's viewport can still
    // be empty when rendering an offscreen frame before the first exposure.
    return alignedRect(*this, boundingRect());
}

void PixelAlignedFrame::geometryChange(const QRectF &geometry, const QRectF &previous) {
    PixelAlignedItem::geometryChange(geometry, previous);
    if (geometry.size() != previous.size())
        emit pixelBoundsChanged();
}

void PixelAlignedFrame::itemChange(ItemChange change, const ItemChangeData &data) {
    PixelAlignedItem::itemChange(change, data);
    if (change == ItemTransformHasChanged || change == ItemDevicePixelRatioHasChanged ||
        change == ItemSceneChange)
        emit pixelBoundsChanged();
}

PixelAlignedRect::PixelAlignedRect(QQuickItem *parent, Qt::Edge edge)
    : PixelAlignedItem(parent), m_edge(edge) {
    setFlag(ItemHasContents);
    connect(this, &PixelAlignedRect::edgeChanged, this, &QQuickItem::update);
}

void PixelAlignedRect::setColor(const QColor &color) {
    if (m_color == color)
        return;
    m_color = color;
    update();
    emit colorChanged();
}

void PixelAlignedRect::itemChange(ItemChange change, const ItemChangeData &data) {
    PixelAlignedItem::itemChange(change, data);
    if (change == ItemTransformHasChanged || change == ItemDevicePixelRatioHasChanged)
        update();
}

QSGNode *PixelAlignedRect::updatePaintNode(QSGNode *node, UpdatePaintNodeData *) {
    auto *rect = node ? static_cast<QSGSimpleRectNode *>(node) : new QSGSimpleRectNode;
    rect->setRect(alignedRect(*this, boundingRect(), m_edge));
    rect->setColor(m_color);
    return rect;
}

PixelAlignedPaintedItem::PixelAlignedPaintedItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setSmooth(false);
    setFlag(ItemObservesViewport);
}

QRectF PixelAlignedPaintedItem::clipRect() const {
    return alignedRect(*this, boundingRect());
}

qreal PixelAlignedPaintedItem::screenScale() const {
    return pixelRatio(*this);
}

void PixelAlignedPaintedItem::useScreenScale(QPainter &painter) const {
    if (!window() || !textureSize().isEmpty())
        return;
    // The texture dimensions round independently. Keep both axes at the same DPR.
    const auto dpr = screenScale();
    const auto transform = painter.deviceTransform();
    if (!qFuzzyCompare(float(dpr), float(transform.m11())) ||
        !qFuzzyCompare(float(dpr), float(transform.m22())))
        painter.scale(dpr / transform.m11(), dpr / transform.m22());
}

QPointF PixelAlignedPaintedItem::textureOffset() const {
    return alignedOriginOffset(*this);
}

void PixelAlignedPaintedItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickPaintedItem::itemChange(change, data);
    if (change == ItemTransformHasChanged || change == ItemDevicePixelRatioHasChanged)
        update();
}

QSGNode *PixelAlignedPaintedItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) {
    auto *root = static_cast<QSGTransformNode *>(oldNode);
    auto *texture = QQuickPaintedItem::updatePaintNode(root ? root->firstChild() : nullptr, data);
    if (!texture) {
        delete root;
        return nullptr;
    }
    if (!root) {
        root = new QSGTransformNode;
        root->appendChildNode(texture);
    }

    // Quick rounds the quad in logical units, then the texture in device pixels.
    // Match both roundings so a texel is never duplicated or lost at fractional DPI.
    const auto offset = textureOffset();
    QMatrix4x4 alignment;
    alignment.translate(offset.x(), offset.y());
    const auto quad = size().toSize();
    if (textureSize().isEmpty() && !quad.isEmpty()) {
        const auto dpr = screenScale();
        const auto pixels = quad * dpr;
        alignment.scale(pixels.width() / (quad.width() * dpr),
                        pixels.height() / (quad.height() * dpr));
    }
    if (root->matrix() != alignment)
        root->setMatrix(alignment);
    return root;
}
