#include <lite/GUI/Controls/LevelMeterViewModel.h>

#include <QTimer>
#include <QVariantAnimation>

#include <lite/GUI/Animation/AnimationUtils.h>
#include <lite/GUI/Utils/VolumeUtils.h>

LevelMeterViewModel::LevelMeterViewModel(QObject *parent)
    : LevelMeterViewModel(2500, 1000, parent) {
}

LevelMeterViewModel::LevelMeterViewModel(int peakHoldTime, int decayTime, QObject *parent)
    : QObject(parent), m_peakHoldTime(peakHoldTime), m_decayTime(decayTime) {
    const auto initializeChannel = [this](ChannelData &channel) {
        channel.peakHoldTimer = new QTimer(this);
        channel.peakHoldTimer->setSingleShot(true);
        channel.decayAnimation = new QVariantAnimation(this);
        channel.decayAnimation->setDuration(m_decayTime);
        channel.decayAnimation->setEasingCurve(QEasingCurve::InOutCubic);
        channel.decayAnimation->setEndValue(0.0);
        connect(channel.peakHoldTimer, &QTimer::timeout, this,
                [this, &channel] { startDecayAnimation(channel); });
        connect(channel.decayAnimation, &QVariantAnimation::valueChanged, this,
                [this, &channel](const QVariant &value) { handleAnimationUpdate(value, channel); });
    };
    initializeChannel(m_leftChannel);
    initializeChannel(m_rightChannel);
}

void LevelMeterViewModel::setLevels(double dBL, double dBR) {
    m_leftChannel.currentLevel = VolumeUtils::dBToLinear(dBL);
    m_rightChannel.currentLevel = VolumeUtils::dBToLinear(dBR);
    const bool clipLeft = !m_leftChannel.clipped && m_leftChannel.currentLevel > 1;
    const bool clipRight = !m_rightChannel.clipped && m_rightChannel.currentLevel > 1;
    if (clipLeft || clipRight) {
        m_leftChannel.clipped |= clipLeft;
        m_rightChannel.clipped |= clipRight;
        emit clipStateChanged();
    }

    const bool leftChanged = updatePeakValue(m_leftChannel);
    const bool rightChanged = updatePeakValue(m_rightChannel);
    if (leftChanged || rightChanged)
        notifyDisplayedPeakChange();

    emit levelChanged();
}

void LevelMeterViewModel::resetClip() {
    m_leftChannel.clipped = false;
    m_rightChannel.clipped = false;
    emit clipStateChanged();
}

double LevelMeterViewModel::peakValue() const {
    return VolumeUtils::linearTodB(getPeakValueForTextDisplaying());
}

double LevelMeterViewModel::levelL() const {
    return m_leftChannel.currentLevel;
}

double LevelMeterViewModel::levelR() const {
    return m_rightChannel.currentLevel;
}

double LevelMeterViewModel::displayedPeakL() const {
    return m_leftChannel.displayedPeak;
}

double LevelMeterViewModel::displayedPeakR() const {
    return m_rightChannel.displayedPeak;
}

bool LevelMeterViewModel::clippedL() const {
    return m_leftChannel.clipped;
}

bool LevelMeterViewModel::clippedR() const {
    return m_rightChannel.clipped;
}

void LevelMeterViewModel::startDecayAnimation(ChannelData &channel) {
    if (channel.displayedPeak <= 0.0)
        return;

    auto &decay = *channel.decayAnimation;
    AnimationUtils::configureSilently(decay, [&] { decay.setStartValue(channel.displayedPeak); });
    decay.start();
}

bool LevelMeterViewModel::updatePeakValue(ChannelData &channel) {
    if (!(channel.currentLevel > channel.displayedPeak))
        return false;

    auto &decay = *channel.decayAnimation;
    if (decay.state() == QAbstractAnimation::Running)
        AnimationUtils::configureSilently(decay, [&] { decay.stop(); });
    channel.peak = channel.currentLevel;
    channel.displayedPeak = channel.peak;
    channel.peakHoldTimer->start(m_peakHoldTime);
    return true;
}

void LevelMeterViewModel::handleAnimationUpdate(const QVariant &value, ChannelData &channel) {
    channel.displayedPeak = value.toDouble();
    notifyDisplayedPeakChange();
}

void LevelMeterViewModel::notifyDisplayedPeakChange() {
    // Either channel can move its marker without changing the stereo maximum.
    emit peakChanged();
    const auto peakValue = getPeakValueForTextDisplaying();
    if (!qFuzzyCompare(m_lastPeakValue, peakValue)) {
        m_lastPeakValue = peakValue;
        emit peakValueChanged(VolumeUtils::linearTodB(peakValue));
    }
}

double LevelMeterViewModel::getPeakValueForTextDisplaying() const {
    const auto peakL = qFuzzyCompare(m_leftChannel.displayedPeak, 1.0) &&
                               m_leftChannel.peak > m_leftChannel.displayedPeak
                           ? m_leftChannel.peak
                           : m_leftChannel.displayedPeak;
    const auto peakR = qFuzzyCompare(m_rightChannel.displayedPeak, 1.0) &&
                               m_rightChannel.peak > m_rightChannel.displayedPeak
                           ? m_rightChannel.peak
                           : m_rightChannel.displayedPeak;
    return std::max(peakL, peakR);
}
