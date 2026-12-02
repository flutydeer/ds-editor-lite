#include "AudioChannelAxisItem.h"

#include "AudioDbAxis.h"
#include "AudioLaneGeometry.h"
#include "UI/Utils/ScreenTextImage.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QGuiApplication>
#include <QPainter>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGTexture>
#include <algorithm>
#include <utility>

using namespace ClipEditorGlobal;

namespace {
    class AxisNode final : public QSGNode {
    public:
        explicit AxisNode(QQuickWindow *window) : image(window->createImageNode()) {
            image->setOwnsTexture(true);
            image->setFiltering(QSGTexture::Nearest);
            appendChildNode(image);
        }
        QSGImageNode *const image;
        qint64 key = 0;
    };
}

AudioChannelAxisItem::AudioChannelAxisItem(QQuickItem *parent, ThemeSource theme)
    : QQuickItem(parent), m_font(QGuiApplication::font()) {
    setFlag(ItemHasContents);
    setClip(true);
    setImplicitWidth(audioChannelAxisWidth);
    if (theme == ThemeSource::ApplicationPalette) {
        applyTheme();
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &AudioChannelAxisItem::applyTheme);
    }
    requestAxis();
}

void AudioChannelAxisItem::applyTheme() {
    auto *theme = ThemeManager::instance();
    const auto load = [theme](QColor &value, const QString &token) {
        const auto color = theme->semanticColor(token);
        if (color.isValid())
            value = color;
    };
    load(m_tickColor, QStringLiteral("timeline.ruler.barTick"));
    load(m_labelColor, QStringLiteral("timeline.ruler.beatScale"));
    load(m_infiniteLabelColor, QStringLiteral("control.foreground.disabled"));
    load(m_separatorColor, QStringLiteral("border.subtle"));
    load(m_channelTagColor, QStringLiteral("text.secondary"));
    load(m_laneBackgroundColor, QStringLiteral("surface.panel"));
    requestAxis();
}

void AudioChannelAxisItem::requestAxis() {
    polish();
    update();
}

void AudioChannelAxisItem::setHostBackground(std::function<QImage()> source) {
    m_background = std::move(source);
    requestAxis();
}

void AudioChannelAxisItem::setHostOrigin(const QPointF &origin) {
    if (m_hostOrigin != origin) {
        m_hostOrigin = origin;
        requestAxis();
    }
}

void AudioChannelAxisItem::setAxisFont(const QFont &font) {
    if (m_font != font) {
        m_font = font;
        requestAxis();
    }
}

void AudioChannelAxisItem::geometryChange(const QRectF &next, const QRectF &previous) {
    QQuickItem::geometryChange(next, previous);
    requestAxis();
}

void AudioChannelAxisItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged ||
        change == ItemTransformHasChanged)
        requestAxis();
}

void AudioChannelAxisItem::updatePolish() {
    if (!window() || size().isEmpty()) {
        m_image = {};
        return;
    }
    const qreal dpr = float(window()->effectiveDevicePixelRatio());
    const auto scene = mapToScene({}) * dpr;
    const auto absolute = scene + m_hostOrigin * dpr;
    const auto phase = absolute - absolute.toPoint();
    const auto pixels = (size() * dpr).toSize();
    m_target = QRectF((scene.toPoint() - scene) / dpr, QSizeF(pixels) / dpr);
    QImage surface;
    if (m_background && m_laneBackgroundColor.alpha() < 255)
        surface = m_background();
    if (surface.size() != pixels || surface.isNull()) {
        const bool opaque = m_laneBackgroundColor.alpha() == 255;
        surface = QImage(pixels, opaque ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied);
        surface.fill(opaque ? m_laneBackgroundColor : Qt::transparent);
    }
    if (surface.format() == QImage::Format_RGB32) {
        ScreenTextImage raster(std::move(surface));
        paintAxis(raster, dpr, phase);
        m_image = static_cast<const QImage &>(raster);
    } else {
        paintAxis(surface, dpr, phase);
        m_image = std::move(surface);
    }
}

QSGNode *AudioChannelAxisItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = static_cast<AxisNode *>(old);
    if (m_image.isNull()) {
        delete node;
        return nullptr;
    }
    if (!node)
        node = new AxisNode(window());
    if (node->key != m_image.cacheKey()) {
        if (auto *texture = window()->createTextureFromImage(m_image)) {
            node->image->setTexture(texture);
            node->key = m_image.cacheKey();
        }
    }
    node->image->setRect(m_target);
    return node;
}

void AudioChannelAxisItem::paintAxis(QImage &image, qreal dpr, const QPointF &phase) {
    image.setDevicePixelRatio(dpr);
    QPainter painter(&image);
    painter.translate(phase / dpr);
    painter.setFont(m_font);
    const auto bounds = boundingRect();
    const auto lanes = AudioLaneGeometry::laneCount(m_channelCount);

    // The minimum spacing follows the font so labels never overlap once the
    // platform picks a taller default face
    const auto minLabelSpacing =
        std::max(audioDbAxisMinLabelSpacing, painter.fontMetrics().height() + 2);

    AudioDbAxis::Colors colors;
    colors.tickColor = m_tickColor;
    colors.labelColor = m_labelColor;
    colors.infiniteLabelColor = m_infiniteLabelColor;
    colors.separatorColor = m_separatorColor;
    colors.channelTagColor = m_channelTagColor;

    const auto ticks = AudioDbAxis::buildTicks(AudioLaneGeometry::laneHalfHeight(bounds, m_channelCount),
                                              minLabelSpacing);
    for (auto lane = 0; lane < lanes; lane++) {
        const auto laneRect = AudioLaneGeometry::laneRect(bounds, m_channelCount, lane);
        if (laneRect.isEmpty())
            continue;
        painter.fillRect(laneRect, m_laneBackgroundColor);
        // Lane separator matching the one the canvas draws, so the bands read as
        // continuous rows across the axis and the waveform
        if (lane > 0) {
            painter.setPen(QPen(m_separatorColor, 1.0));
            const auto y = qRound(laneRect.top()) + 0.5;
            painter.drawLine(QPointF(laneRect.left(), y), QPointF(laneRect.right(), y));
        }
        AudioDbAxis::paint(&painter, laneRect, ticks,
                           AudioLaneGeometry::channelTag(m_channelCount, lane), colors);
    }

    // Every lane shares the canvas tone, so the column needs its own edge to read
    // as a column. Drawn after the bands so the lane separators cannot interrupt it.
    painter.setPen(QPen(m_separatorColor, 1.0));
    const auto edge = std::floor(bounds.right()) - 0.5;
    painter.drawLine(QPointF(edge, bounds.top()), QPointF(edge, bounds.bottom()));
}

void AudioChannelAxisItem::setChannelCount(const int count) {
    if (m_channelCount == count)
        return;
    m_channelCount = count;
    requestAxis();
}

int AudioChannelAxisItem::channelCount() const {
    return m_channelCount;
}

QColor AudioChannelAxisItem::tickColor() const {
    return m_tickColor;
}

void AudioChannelAxisItem::setTickColor(const QColor &color) {
    m_tickColor = color;
    requestAxis();
}

QColor AudioChannelAxisItem::labelColor() const {
    return m_labelColor;
}

void AudioChannelAxisItem::setLabelColor(const QColor &color) {
    m_labelColor = color;
    requestAxis();
}

QColor AudioChannelAxisItem::infiniteLabelColor() const {
    return m_infiniteLabelColor;
}

void AudioChannelAxisItem::setInfiniteLabelColor(const QColor &color) {
    m_infiniteLabelColor = color;
    requestAxis();
}

QColor AudioChannelAxisItem::separatorColor() const {
    return m_separatorColor;
}

void AudioChannelAxisItem::setSeparatorColor(const QColor &color) {
    m_separatorColor = color;
    requestAxis();
}

QColor AudioChannelAxisItem::channelTagColor() const {
    return m_channelTagColor;
}

void AudioChannelAxisItem::setChannelTagColor(const QColor &color) {
    m_channelTagColor = color;
    requestAxis();
}

QColor AudioChannelAxisItem::laneBackgroundColor() const {
    return m_laneBackgroundColor;
}

void AudioChannelAxisItem::setLaneBackgroundColor(const QColor &color) {
    m_laneBackgroundColor = color;
    requestAxis();
}
