#ifndef ENVELOPECURVEVIEW_H
#define ENVELOPECURVEVIEW_H

#include "UI/Quick/PixelAlignment.h"

#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QPointF>
#include <QPolygonF>
#include <QTimer>

#include <functional>

class QPainter;

struct EnvelopeDot {
    Q_GADGET
    Q_PROPERTY(QPointF center MEMBER center)
    Q_PROPERTY(double opacity MEMBER opacity)
public:
    QPointF center;
    double opacity;
};

/// Editable ADSR envelope of the MIDI synthesizer. The curve is laid out in a
/// fixed time window so different settings stay comparable, and three handles
/// edit it: the attack time, the decay time together with the sustain level,
/// and the release time. The item can also play the envelope back for
/// sounding notes, which draws a dot that follows the same curve the
/// synthesizer shapes.
class EnvelopeCurveView : public PixelAlignedPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QList<EnvelopeDot> voiceDots READ voiceDots NOTIFY voiceDotsChanged)
    Q_PROPERTY(int attack READ attack WRITE setAttack NOTIFY attackChanged)
    Q_PROPERTY(int decay READ decay WRITE setDecay NOTIFY decayChanged)
    Q_PROPERTY(double sustain READ sustain WRITE setSustain NOTIFY sustainChanged)
    Q_PROPERTY(int release READ release WRITE setRelease NOTIFY releaseChanged)
    Q_PROPERTY(QColor panelColor READ panelColor WRITE setPanelColor)
    Q_PROPERTY(QColor curveColor READ curveColor WRITE setCurveColor)
    Q_PROPERTY(QColor gridColor READ gridColor WRITE setGridColor)
    Q_PROPERTY(QColor gridMajorColor READ gridMajorColor WRITE setGridMajorColor)
    Q_PROPERTY(QColor labelColor READ labelColor WRITE setLabelColor)
    Q_PROPERTY(QColor handleFillColor READ handleFillColor WRITE setHandleFillColor)
    Q_PROPERTY(QColor handleActiveColor READ handleActiveColor WRITE setHandleActiveColor)

public:
    enum class Handle { None, Attack, DecaySustain, Release };

    // The window fits the longest attack, decay and release, and the value
    // limits are shared with the controls that edit the same parameters.
    static constexpr int kWindowMsec = 1200;
    static constexpr int kMaxAttackMsec = 100;
    static constexpr int kMaxDecayMsec = 1000;
    static constexpr int kMaxReleaseMsec = 100;

    explicit EnvelopeCurveView(QQuickItem *parent = nullptr);

    [[nodiscard]] int attack() const;
    [[nodiscard]] int decay() const;
    [[nodiscard]] double sustain() const;
    [[nodiscard]] int release() const;

    /// Values a double click on a handle restores.
    void setDefaults(int attackMsec, int decayMsec, double sustainRatio, int releaseMsec);

    /// Plays the envelope of a note that starts now. Calling it again for the
    /// same key restarts the dot, matching a repeated key press.
    Q_INVOKABLE void noteOn(int key);
    /// Plays the release segment of a note. A note released before its decay
    /// reached the sustain level keeps following the drawn decay curve and
    /// fades out instead of jumping to the sustain node.
    Q_INVOKABLE void noteOff(int key);
    Q_INVOKABLE void allNotesOff();
    /// Centre of the playhead dot of \p key in item coordinates, or a null
    /// point when the note is not sounding.
    [[nodiscard]] QPointF voicePosition(int key) const;

    /// Position of an envelope handle in item coordinates, or a null point
    /// while the item has no area to lay the curve out in.
    [[nodiscard]] QPointF handlePosition(Handle handle) const;

    /// Replaces the elapsed milliseconds the playhead reads, so a test can step
    /// an envelope instead of waiting for the wall clock. An empty function
    /// restores the internal clock.
    void setElapsedTimeSource(std::function<qint64()> source);

    [[nodiscard]] QColor panelColor() const;
    void setPanelColor(const QColor &color);
    [[nodiscard]] QColor curveColor() const;
    void setCurveColor(const QColor &color);
    [[nodiscard]] QColor gridColor() const;
    void setGridColor(const QColor &color);
    [[nodiscard]] QColor gridMajorColor() const;
    void setGridMajorColor(const QColor &color);
    [[nodiscard]] QColor labelColor() const;
    void setLabelColor(const QColor &color);
    [[nodiscard]] QColor handleFillColor() const;
    void setHandleFillColor(const QColor &color);
    [[nodiscard]] QColor handleActiveColor() const;
    void setHandleActiveColor(const QColor &color);

public slots:
    /// Value setters emit the matching change signal so the controls that edit
    /// the same parameter stay in sync. A value that does not change is a no-op.
    void setAttack(int msec);
    void setDecay(int msec);
    void setSustain(double ratio);
    void setRelease(int msec);

signals:
    void voiceDotsChanged();
    void attackChanged(int msec);
    void decayChanged(int msec);
    void sustainChanged(double ratio);
    void releaseChanged(int msec);

protected:
    void paint(QPainter *painter) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void mouseUngrabEvent() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;

private:
    struct Layout {
        QRectF plot;
        double pixelsPerMsec = 0;

        [[nodiscard]] bool isValid() const;
        [[nodiscard]] double xOf(double msec) const;
        [[nodiscard]] double msecOf(double x) const;
        [[nodiscard]] double yOf(double level) const;
    };

    struct Voice {
        int attackMsec = 0;
        int decayMsec = 0;
        double sustain = 0;
        int releaseMsec = 0;
        qint64 startedAt = 0;
        qint64 releasedAt = -1;
        double releaseLevel = 0;
        bool traceRelease = false;
    };

    [[nodiscard]] Layout layout() const;
    [[nodiscard]] Handle handleAt(const QPointF &pos) const;
    [[nodiscard]] QPolygonF curvePoints() const;
    [[nodiscard]] QPointF voicePosition(const Voice &voice, const Layout &geo, qint64 now) const;
    [[nodiscard]] double voiceLevel(const Voice &voice, qint64 now) const;
    [[nodiscard]] double voiceX(const Voice &voice, qint64 now) const;
    [[nodiscard]] double voiceOpacity(const Voice &voice, qint64 now) const;
    [[nodiscard]] qint64 elapsedMsec() const;
    void advanceVoices();
    void updateHover(const QPointF &pos);
    void paintPanel(QPainter &painter) const;
    void paintGrid(QPainter &painter, const Layout &layout) const;
    void paintCurve(QPainter &painter, const QPolygonF &points, const Layout &layout) const;
    void paintLabels(QPainter &painter, const Layout &layout) const;
    void paintHandles(QPainter &painter) const;
    [[nodiscard]] QList<EnvelopeDot> voiceDots() const;

    int m_attack = 10;
    int m_decay = 1000;
    double m_sustain = 0.5;
    int m_release = 50;

    int m_defaultAttack = 10;
    int m_defaultDecay = 1000;
    double m_defaultSustain = 0.5;
    int m_defaultRelease = 50;

    Handle m_hoveredHandle = Handle::None;
    Handle m_dragHandle = Handle::None;
    QPointF m_dragOrigin;
    int m_dragStartAttack = 0;
    int m_dragStartDecay = 0;
    double m_dragStartSustain = 0;
    int m_dragStartRelease = 0;

    QHash<int, Voice> m_voices;
    QElapsedTimer m_clock;
    std::function<qint64()> m_elapsedTimeSource;
    QTimer m_animationTimer;

    QColor m_panelColor;
    QColor m_curveColor;
    QColor m_gridColor;
    QColor m_gridMajorColor;
    QColor m_labelColor;
    QColor m_handleFillColor;
    QColor m_handleActiveColor;
};

#endif // ENVELOPECURVEVIEW_H
