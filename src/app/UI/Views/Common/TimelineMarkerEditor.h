#pragma once

#include <lite/GUI/Animation/IAnimatable.h>
#include <QElapsedTimer>
#include <QFont>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <optional>

class QWidget;

class TimelineMarkerEditor : public QObject, public IAnimatable {
    Q_OBJECT
    Q_PROPERTY(bool isTempo READ isTempo CONSTANT)
    Q_PROPERTY(QString numberText READ numberText NOTIFY valuesChanged)
    Q_PROPERTY(QVariantList denominators READ denominators NOTIFY valuesChanged)
    Q_PROPERTY(int denominatorIndex READ denominatorIndex NOTIFY valuesChanged)
    Q_PROPERTY(QString tapText READ tapText NOTIFY tapChanged)
    Q_PROPERTY(qreal tapProgress READ tapProgress NOTIFY tapChanged)
    Q_PROPERTY(bool stable READ stable NOTIFY tapChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY appearanceChanged)
    Q_PROPERTY(int stepModifier READ stepModifier NOTIFY appearanceChanged)
    Q_PROPERTY(qreal animationScale READ animationScale NOTIFY appearanceChanged)
public:
    enum class Kind { Tempo, TimeSignature };
    TimelineMarkerEditor(Kind kind, QWidget *owner, QObject *parent,
                         std::function<qint64()> now = {});

    bool isTempo() const {
        return m_kind == Kind::Tempo;
    }

    void setTempo(double tempo);

    double tempo() const {
        return m_tempo;
    }

    void setSignature(int numerator, int denominator);

    int numerator() const {
        return m_numerator;
    }

    int denominator() const {
        return m_denominator;
    }

    QString numberText() const;
    QVariantList denominators() const;
    int denominatorIndex() const;
    QString tapText() const;

    qreal tapProgress() const {
        return m_progress;
    }

    bool stable() const {
        return m_stable;
    }

    QFont controlFont() const;
    QVariantMap colors() const;
    int stepModifier() const;
    qreal animationScale() const;
    Q_INVOKABLE bool submitNumber(const QString &text);
    Q_INVOKABLE void stepNumber(int steps);
    Q_INVOKABLE void selectDenominator(int index);
    Q_INVOKABLE void selectPreset(int numerator, int denominator);
    Q_INVOKABLE void recordTap();
    void resetTapTempo();

signals:
    void tempoEdited(double value);
    void signatureEdited(int numerator, int denominator);
    void valuesChanged();
    void tapChanged();
    void tapReset();
    void appearanceChanged();
    void languageChanged();

private:
    void afterSetAnimationEnabled(bool) override {
        emit appearanceChanged();
    }

    void afterSetTimeScale(double) override {
        emit appearanceChanged();
    }

    void editNumber(double value);
    bool eventFilter(QObject *watched, QEvent *event) override;
    Kind m_kind;
    QWidget *m_owner;
    double m_tempo = 0.001;
    int m_numerator = 4;
    int m_denominator = 4;
    QList<int> m_denominators{1, 2, 4, 8, 16, 32, 64, 128};
    QElapsedTimer m_clock;
    std::function<qint64()> m_now;
    std::optional<qint64> m_lastTap;
    QList<qint64> m_intervals;
    QTimer m_expiry;
    int m_displayedBpm = 0;
    bool m_hasReading = false;
    bool m_tapping = false;
    bool m_stable = false;
    qreal m_progress = 0;
};
