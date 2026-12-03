#ifndef AUDIOCHANNELAXISVIEW_H
#define AUDIOCHANNELAXISVIEW_H

#include <QQuickWidget>
#include "AudioChannelAxisItem.h"

class QuickWidgetPresentation;

class AudioChannelAxisView final : public QQuickWidget {
    Q_OBJECT
    Q_PROPERTY(QColor tickColor READ tickColor WRITE setTickColor)
    Q_PROPERTY(QColor labelColor READ labelColor WRITE setLabelColor)
    Q_PROPERTY(QColor infiniteLabelColor READ infiniteLabelColor WRITE setInfiniteLabelColor)
    Q_PROPERTY(QColor separatorColor READ separatorColor WRITE setSeparatorColor)
    Q_PROPERTY(QColor channelTagColor READ channelTagColor WRITE setChannelTagColor)
    Q_PROPERTY(QColor laneBackgroundColor READ laneBackgroundColor WRITE setLaneBackgroundColor)

public:
    explicit AudioChannelAxisView(QWidget *parent = nullptr);
    void attachQuickPresentation(QQuickItem *slot);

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
    void changeEvent(QEvent *event) override;

private:
    AudioChannelAxisItem *const m_item;
    QuickWidgetPresentation *m_presentation;
};

#endif // AUDIOCHANNELAXISVIEW_H
