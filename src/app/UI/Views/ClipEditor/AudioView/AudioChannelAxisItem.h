#pragma once

#include <QColor>
#include <QQuickItem>
#include <QFont>
#include <QImage>
#include <functional>

// Decibel ruler for the audio channel lanes.
class AudioChannelAxisItem final : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(int channelCount READ channelCount WRITE setChannelCount)
    Q_PROPERTY(QFont axisFont READ axisFont WRITE setAxisFont)
    Q_PROPERTY(QColor tickColor READ tickColor WRITE setTickColor)
    Q_PROPERTY(QColor labelColor READ labelColor WRITE setLabelColor)
    Q_PROPERTY(QColor infiniteLabelColor READ infiniteLabelColor WRITE setInfiniteLabelColor)
    Q_PROPERTY(QColor separatorColor READ separatorColor WRITE setSeparatorColor)
    Q_PROPERTY(QColor channelTagColor READ channelTagColor WRITE setChannelTagColor)
    Q_PROPERTY(QColor laneBackgroundColor READ laneBackgroundColor WRITE setLaneBackgroundColor)

public:
    enum class ThemeSource { ApplicationPalette, HostProperties };
    explicit AudioChannelAxisItem(QQuickItem *parent = nullptr,
                                  ThemeSource theme = ThemeSource::ApplicationPalette);
    void setAxisFont(const QFont &font);
    const QFont &axisFont() const { return m_font; }
    void setHostOrigin(const QPointF &origin);
    void setHostBackground(std::function<QImage()> source);

    void setChannelCount(int count);
    [[nodiscard]] int channelCount() const;

    QColor tickColor() const;
    void setTickColor(const QColor &color);
    QColor labelColor() const;
    void setLabelColor(const QColor &color);
    QColor infiniteLabelColor() const;
    void setInfiniteLabelColor(const QColor &color);
    QColor separatorColor() const;
    void setSeparatorColor(const QColor &color);
    QColor channelTagColor() const;
    void setChannelTagColor(const QColor &color);
    QColor laneBackgroundColor() const;
    void setLaneBackgroundColor(const QColor &color);

protected:
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    void applyTheme();
    void requestAxis();
    void paintAxis(QImage &image, qreal dpr, const QPointF &phase);
    QFont m_font;
    QPointF m_hostOrigin;
    std::function<QImage()> m_background;
    QImage m_image;
    QRectF m_target;
    int m_channelCount = 1;
    QColor m_tickColor = {90, 96, 110};
    QColor m_labelColor = {140, 146, 160};
    QColor m_infiniteLabelColor = {110, 116, 130};
    QColor m_separatorColor = {60, 65, 78};
    QColor m_channelTagColor = {96, 102, 116};
    QColor m_laneBackgroundColor = {32, 35, 43};
};
