#ifndef AUDIOVIEW_H
#define AUDIOVIEW_H

#include "AudioViewContent.h"
#include "Interface/EditorViewState.h"

#include <QObject>

class AudioChannelAxisItem;
class AudioClip;
class AudioCanvasItem;
class QQuickItem;
class QWheelEvent;
class QEvent;
class TimelineItem;

// Read-only view of an audio clip: one waveform lane per channel plus a dB axis
// on the left, sharing the time ruler with the piano roll. It occupies the same
// place in the clip editor and switches in by clip type, so a stereo clip shows
// its two channels instead of an empty piano roll.
class AudioView final : public QObject {
    Q_OBJECT

public:
    explicit AudioView(QObject *parent = nullptr);
    ~AudioView() override;

    void setDataContext(AudioClip *clip);
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const { return m_quickContent; }
    void setTrackColorIndex(int index);
    [[nodiscard]] PianoRollViewState viewState() const;
    bool centerAt(double tick) const;
    bool setTimeViewport(double centerTick, double horizontalScale) const;
    [[nodiscard]] double scaleX() const;
    [[nodiscard]] int horizontalBarValue() const;

public slots:
    void onWheelHorScale(QWheelEvent *event) const;
    void onWheelHorScroll(QWheelEvent *event) const;
    void setHorizontalBarValue(int value) const;
    void setPlaybackPosition(double tick) const;
    void setLastPlaybackPosition(double tick) const;

signals:
    void scaleChanged(double horizontal);
    void horizontalBarValueChanged(int value);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void connectCanvas();
    void applyContent();
    void refreshContent();
    void updateContentVisibility() const;
    void updateQuickAppearance() const;
    [[nodiscard]] AudioViewContent buildContent() const;

    AudioCanvasItem *m_canvas;
    TimelineItem *m_timelineView;
    AudioChannelAxisItem *m_axisView;
    AudioClip *m_clip = nullptr;
    int m_trackColorIndex = 0;
    QQuickItem *m_quickContent = nullptr;
};

#endif // AUDIOVIEW_H
