#ifndef DS_EDITOR_LITE_SPEAKERMIXBAR_H
#define DS_EDITOR_LITE_SPEAKERMIXBAR_H

#include <QQuickItem>
#include <QVector>
#include <QString>
#include <QColor>

struct SpeakerMixSegment {
    Q_GADGET
    Q_PROPERTY(QRect bounds MEMBER bounds)
    Q_PROPERTY(QColor color MEMBER color)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(int percentage MEMBER percentage)
    Q_PROPERTY(bool dragging MEMBER dragging)
public:
    QRect bounds;
    QColor color;
    QString name;
    int percentage;
    bool dragging;
};

class SpeakerMixBar : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QList<SpeakerMixSegment> segments READ segments NOTIFY segmentsChanged)
    Q_PROPERTY(int trackInset READ trackInset CONSTANT)

public:
    struct Source {
        QString name;
        QColor color;
    };

    explicit SpeakerMixBar(QQuickItem *parent = nullptr);
    void setSources(QList<Source> sources, const QVector<double> &values);
    void setDoubleValues(const QVector<double> &values);
    QVector<int> getValues() const;
    QVector<double> getDoubleValues() const;

    double segmentStartPercent(int index) const {
        return m_dividers.value(index);
    }

    static constexpr int trackInset() {
        return 1;
    }

signals:
    void segmentsChanged();
    void valuesChanged(const QVector<double> &values);

protected:
    void hoverMoveEvent(QHoverEvent *event) override;
    void mouseUngrabEvent() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void updateDividers();
    int trackWidth() const;
    int trackHeight() const;
    QRect getHandleRect(int dividerIndex) const;
    int findHandleAtPosition(const QPoint &position) const;
    int valueToPixel(double value) const;
    double pixelToSnappedValue(int pixel) const;
    QList<SpeakerMixSegment> segments() const;

    QVector<double> m_values;
    QList<Source> m_sources;
    QVector<double> m_dividers;
    QVector<double> m_dragStartValues;
    int m_draggingIndex = -1;
    int m_dragOffset = 0;
    bool m_dragSplitResolved = false;

    static constexpr int handleWidth = 6;
    static constexpr int handleTouchMargin = 3;
};

#endif
