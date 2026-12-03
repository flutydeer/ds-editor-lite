#ifndef PHONEMEVIEW_H
#define PHONEMEVIEW_H

#include <QQuickWidget>

class PhonemeItem;
class SingingClip;
class ToolTip;
class QuickWidgetPresentation;

class PhonemeView final : public QQuickWidget {
    Q_OBJECT
    Q_PROPERTY(QColor hintTextColor READ hintTextColor WRITE setHintTextColor)
    Q_PROPERTY(QColor textColor READ textColor WRITE setTextColor)
    Q_PROPERTY(QColor positionLineColor READ positionLineColor WRITE setPositionLineColor)
    Q_PROPERTY(
        QColor lastPositionLineColor READ lastPositionLineColor WRITE setLastPositionLineColor)
    Q_PROPERTY(QColor noteBoundaryColor READ noteBoundaryColor WRITE setNoteBoundaryColor)
    Q_PROPERTY(QColor waveformColor READ waveformColor WRITE setWaveformColor)

public:
    explicit PhonemeView(QWidget *parent = nullptr);
    ~PhonemeView() override;
    void setDataContext(SingingClip *clip);
    void setTrackColorIndex(int index);
    void attachQuickPresentation(QQuickItem *slot);

signals:
    void wheelHorScale(QWheelEvent *event);
    void wheelHorScroll(QWheelEvent *event);
    void waveformReady(int pieceId);

public slots:
    void setTimeRange(double startTick, double endTick);
    void setPosition(double tick);
    void setLastPosition(double tick);

protected:
    bool event(QEvent *event) override;

private:
    QColor hintTextColor() const;
    void setHintTextColor(const QColor &color);
    QColor textColor() const;
    void setTextColor(const QColor &color);
    QColor positionLineColor() const;
    void setPositionLineColor(const QColor &color);
    QColor lastPositionLineColor() const;
    void setLastPositionLineColor(const QColor &color);
    QColor noteBoundaryColor() const;
    void setNoteBoundaryColor(const QColor &color);
    QColor waveformColor() const;
    void setWaveformColor(const QColor &color);

    PhonemeItem *m_item;
    QuickWidgetPresentation *m_presentation = nullptr;
    ToolTip *m_tooltip = nullptr;
};

#endif // PHONEMEVIEW_H
