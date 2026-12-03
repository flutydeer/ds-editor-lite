#include "TimelineMarkerEditor.h"
#include "UI/Utils/NumericExpression.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QLocale>
#include <QWidget>
#include <QStyle>
#include <cmath>
#include <limits>
#include <numeric>

namespace {
    constexpr int tapTimeout = 3000;
    constexpr qsizetype stableIntervals = 16;
    constexpr qsizetype retainedIntervals = 32;
    constexpr double stableHysteresis = 0.75;

    QLocale numberLocale() {
        QLocale locale;
        locale.setNumberOptions(locale.numberOptions() | QLocale::OmitGroupSeparator);
        return locale;
    }
}

TimelineMarkerEditor::TimelineMarkerEditor(Kind kind, QWidget *owner, QObject *parent,
                                           std::function<qint64()> now)
    : QObject(parent), m_kind(kind), m_owner(owner), m_now(std::move(now)) {
    m_clock.start();
    if (!m_now)
        m_now = [this] { return m_clock.elapsed(); };
    m_expiry.setInterval(tapTimeout);
    m_expiry.setSingleShot(true);
    connect(&m_expiry, &QTimer::timeout, this, [this] {
        m_lastTap.reset();
        m_intervals.clear();
    });
    if (m_owner)
        m_owner->installEventFilter(this);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TimelineMarkerEditor::appearanceChanged);
    initializeAnimation();
}

bool TimelineMarkerEditor::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_owner) {
        if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange)
            emit appearanceChanged();
        else if (event->type() == QEvent::LanguageChange || event->type() == QEvent::LocaleChange) {
            emit valuesChanged();
            emit tapChanged();
            emit languageChanged();
        }
    }
    return QObject::eventFilter(watched, event);
}

void TimelineMarkerEditor::setTempo(double tempo) {
    if (!std::isfinite(tempo))
        return;
    const double rounded = QLocale::c().toString(qMax(0.001, tempo), 'f', 3).toDouble();
    if (m_tempo != rounded) {
        m_tempo = rounded;
        emit valuesChanged();
    }
}

void TimelineMarkerEditor::setSignature(int numerator, int denominator) {
    if (m_numerator == numerator && m_denominator == denominator)
        return;
    m_numerator = numerator;
    m_denominator = denominator;
    if (!m_denominators.contains(denominator))
        m_denominators.append(denominator);
    emit valuesChanged();
}

QString TimelineMarkerEditor::numberText() const {
    return isTempo() ? numberLocale().toString(m_tempo, 'f', 3)
                     : numberLocale().toString(qMax(1, m_numerator));
}

QVariantList TimelineMarkerEditor::denominators() const {
    QVariantList entries;
    for (int value : m_denominators)
        entries.append(QLocale().toString(value));
    return entries;
}

int TimelineMarkerEditor::denominatorIndex() const {
    return int(m_denominators.indexOf(m_denominator));
}

bool TimelineMarkerEditor::submitNumber(const QString &text) {
    const auto value = NumericExpression::evaluate(text);
    if (!std::isfinite(value))
        return false;
    editNumber(value);
    return true;
}

void TimelineMarkerEditor::editNumber(double value) {
    if (isTempo()) {
        const auto previous = m_tempo;
        setTempo(value);
        if (m_tempo != previous)
            emit tempoEdited(m_tempo);
    } else {
        selectPreset(int(qBound(1., value, double(std::numeric_limits<int>::max()))),
                     m_denominator);
    }
}

void TimelineMarkerEditor::stepNumber(int steps) {
    editNumber((isTempo() ? m_tempo : m_numerator) + steps);
}

void TimelineMarkerEditor::selectDenominator(int index) {
    if (index >= 0 && index < m_denominators.size())
        selectPreset(m_numerator, m_denominators.at(index));
}

void TimelineMarkerEditor::selectPreset(int numerator, int denominator) {
    if (m_numerator == numerator && m_denominator == denominator)
        return;
    setSignature(numerator, denominator);
    emit signatureEdited(numerator, denominator);
}

QString TimelineMarkerEditor::tapText() const {
    if (m_hasReading)
        return QStringLiteral("%L1 BPM").arg(m_displayedBpm);
    return m_tapping ? QCoreApplication::translate("TempoEditWidget", "Keep Tapping")
                     : QCoreApplication::translate("TempoEditWidget", "Tap Tempo");
}

void TimelineMarkerEditor::recordTap() {
    const auto now = m_now();
    const auto elapsed = m_lastTap ? now - *m_lastTap : tapTimeout;
    m_lastTap = now;
    m_expiry.start();
    m_tapping = true;
    if (elapsed >= tapTimeout) {
        m_intervals.clear();
        m_hasReading = false;
        m_progress = 0;
        m_stable = false;
    } else if (elapsed > 0) {
        m_intervals.append(elapsed);
        if (m_intervals.size() > retainedIntervals)
            m_intervals.removeFirst();
        const auto sum = std::accumulate(m_intervals.cbegin(), m_intervals.cend(), qint64(0));
        const double bpm = 60000. * m_intervals.size() / double(sum);
        if (!m_hasReading || m_intervals.size() < stableIntervals ||
            std::abs(bpm - m_displayedBpm) > stableHysteresis)
            m_displayedBpm = qRound(bpm);
        m_hasReading = true;
        m_stable = m_intervals.size() >= stableIntervals;
        m_progress = double(qMin(m_intervals.size(), stableIntervals)) / stableIntervals;
    }
    emit tapChanged();
}

void TimelineMarkerEditor::resetTapTempo() {
    m_expiry.stop();
    m_lastTap.reset();
    m_intervals.clear();
    m_hasReading = false;
    m_tapping = false;
    m_progress = 0;
    m_stable = false;
    emit tapReset();
    emit tapChanged();
}

QFont TimelineMarkerEditor::controlFont() const {
    return m_owner ? m_owner->font() : QGuiApplication::font();
}

int TimelineMarkerEditor::stepModifier() const {
    return m_owner ? m_owner->style()->styleHint(QStyle::SH_SpinBox_StepModifier)
                   : Qt::ControlModifier;
}

qreal TimelineMarkerEditor::animationScale() const {
    return animationEnabled() ? animationTimeScale() : 0;
}

QVariantMap TimelineMarkerEditor::colors() const {
    QVariantMap result;
    const auto *theme = ThemeManager::instance();
    for (const auto token : {"surface.window",
                             "surface.panel",
                             "surface.popup",
                             "surface.input",
                             "text.primary",
                             "text.secondary",
                             "text.emphasis",
                             "text.accent",
                             "selection.fill",
                             "selection.text",
                             "selection.textFill",
                             "border.strong",
                             "accent.default",
                             "control.fill.default",
                             "control.fill.hover",
                             "control.fill.pressed",
                             "control.fill.disabled",
                             "control.border.default",
                             "control.border.focus",
                             "control.foreground.default",
                             "control.foreground.pressed",
                             "control.foreground.disabled"})
        result.insert(QString::fromLatin1(token), theme->semanticColor(QString::fromLatin1(token)));
    return result;
}
