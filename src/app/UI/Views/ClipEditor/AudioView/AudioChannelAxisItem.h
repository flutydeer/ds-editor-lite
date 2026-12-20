#pragma once

#include <QColor>
#include <QQuickItem>
#include <QFont>
#include <QImage>

// Decibel ruler for the audio channel lanes.
class AudioChannelAxisItem final : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(int channelCount READ channelCount WRITE setChannelCount)
    Q_PROPERTY(QFont axisFont READ axisFont WRITE setAxisFont)

public:
    explicit AudioChannelAxisItem(QQuickItem *parent = nullptr);
    void setAxisFont(const QFont &font);
    const QFont &axisFont() const { return m_font; }

    void setChannelCount(int count);
    [[nodiscard]] int channelCount() const;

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
