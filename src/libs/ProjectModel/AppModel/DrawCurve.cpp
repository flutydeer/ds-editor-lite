#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>

#include <algorithm>
#include <limits>
#include <numeric>

bool DrawCurveSampleBudget::reserve(const int step, const qint64 count) {
    if ((requiredStep && requiredStep != step) || count < 0 || count > remaining)
        return false;
    remaining -= count;
    return true;
}

bool DrawCurve::hasValidRange() const {
    return step > 0 && !isEmpty() &&
           m_values.size() <= (qint64(std::numeric_limits<int>::max()) - localStart()) / step;
}

const QList<int> &DrawCurve::values() const {
    return m_values;
}

bool DrawCurve::isEmpty() const {
    return m_values.isEmpty();
}

QList<int> DrawCurve::mid(const int tick) const {
    if (!hasValidRange() || tick >= localEndTick())
        return {};
    if (tick <= localStart())
        return m_values;
    return m_values.sliced((qint64(tick) - localStart()) / step);
}

void DrawCurve::clip(const int clipStart, const int clipEnd) {
    if (clipStart < localStart())
        eraseTailFrom(clipEnd);
    else if (localEndTick() < clipEnd) {
        const auto removeCount = (clipStart - localStart()) / step;
        removeValueRange(0, removeCount);
        setLocalStart(clipStart);
    } else if (clipStart > localStart() && clipEnd < localEndTick()) {
        eraseTailFrom(clipEnd);
        const auto removeCount = (clipStart - localStart()) / step;
        removeValueRange(0, removeCount);
        setLocalStart(clipStart);
    }
}

void DrawCurve::setValues(const QList<int> &values) {
    m_values = values;
}

void DrawCurve::insertValue(const int index, const int value) {
    m_values.insert(index, value);
}

void DrawCurve::insertValues(const int index, const QList<int> &values) {
    for (int i = 0; i < values.count(); i++)
        m_values.insert(index + i, values.at(i));
}

void DrawCurve::removeValueRange(const qsizetype i, const qsizetype n) {
    m_values.remove(i, n);
}

void DrawCurve::clearValues() {
    m_values.clear();
}

void DrawCurve::appendValue(const int value) {
    m_values.append(value);
}

void DrawCurve::replaceValue(const int index, const int value) {
    m_values.replace(index, value);
}

bool DrawCurve::mergeWithCurrentPriority(const DrawCurve &other, DrawCurveSampleBudget *budget) {
    if (!hasValidRange() || !other.hasValidRange())
        return false;
    const int curStart = localStart();
    const int otherStart = other.localStart();
    const auto curEnd = localEndTick();
    const auto otherEnd = other.localEndTick();
    if (otherEnd < curStart || curEnd < otherStart)
        return false;
    if (otherStart >= curStart && otherEnd <= curEnd)
        return true;

    // A common lattice must cover both sample spacings and the phase offset.
    const auto offset = qint64(curStart) - otherStart;
    const int commonStep = std::gcd(std::gcd(step, other.step), offset);
    if (commonStep != step || commonStep != other.step) {
        const auto start = std::min(curStart, otherStart);
        const auto end = std::max(curEnd, otherEnd);
        const auto count = (qint64(end) - start) / commonStep;
        DrawCurveSampleBudget defaultBudget;
        auto &available = budget ? *budget : defaultBudget;
        if (!available.reserve(commonStep, count))
            return false;

        QList<int> values;
        values.reserve(count);
        for (qint64 tick = start; tick < end; tick += commonStep) {
            const auto &source = tick >= curStart && tick < curEnd ? *this : other;
            values.append(AppModelUtils::curveValueAt(source, static_cast<int>(tick)));
        }
        m_values = std::move(values);
        setLocalStart(start);
        step = commonStep;
        return true;
    }

    if (otherStart < curStart) {
        auto prefix = other.m_values.first(offset / step);
        prefix.append(m_values);
        m_values = std::move(prefix);
        setLocalStart(otherStart);
    }
    if (curEnd < otherEnd)
        m_values.append(other.m_values.sliced((qint64(curEnd) - otherStart) / step));
    return true;
}

bool DrawCurve::mergeWithOtherPriority(const DrawCurve &other) {
    if (!hasValidRange() || !other.hasValidRange())
        return false;
    if (this == &other)
        return true;

    // Keep edits on a shared grid proportional to the stroke length.
    const auto offset = qint64(other.localStart()) - localStart();
    if (other.step == step && offset >= 0 && offset % step == 0 &&
        other.localStart() <= localEndTick()) {
        const auto index = offset / step;
        if (other.localEndTick() > localEndTick())
            m_values.resize(index + other.m_values.size());
        std::copy(other.m_values.cbegin(), other.m_values.cend(), m_values.begin() + index);
        return true;
    }

    DrawCurve merged(other);
    if (!merged.mergeWithCurrentPriority(*this))
        return false;
    setLocalStart(merged.localStart());
    step = merged.step;
    m_values = std::move(merged.m_values);
    return true;
}

void DrawCurve::erase(const int otherStart, const int otherEnd) {
    if (!hasValidRange() || otherStart >= otherEnd || otherEnd <= localStart() ||
        otherStart >= localEndTick())
        return;
    const int curStart = localStart();
    const auto curEnd = localEndTick();

    if (otherStart <= curStart && otherEnd >= curEnd) {
        clearValues();
        return;
    }

    if (otherStart > curStart) {
        eraseTailFrom(otherStart);
    } else { // otherStart <= curStart
        const auto removeEndIndex = (qint64(otherEnd) - curStart) / step;
        removeValueRange(0, removeEndIndex);
        setLocalStart(otherEnd);
    }
}

void DrawCurve::eraseTail(const qint64 length) {
    if (length <= 0 || !hasValidRange())
        return;
    const auto count = std::min<qint64>(length / step, m_values.size());
    removeValueRange(values().count() - count, count);
}

void DrawCurve::eraseTailFrom(const int tick) {
    const auto length = qint64(localEndTick()) - tick;
    eraseTail(length);
}

int DrawCurve::localEndTick() const {
    return localStart() + step * m_values.count();
}

bool operator==(const DrawCurve &lhs, const DrawCurve &rhs) {
    return lhs.localStart() == rhs.localStart() && lhs.step == rhs.step &&
           lhs.m_values == rhs.m_values;
}

bool operator!=(const DrawCurve &lhs, const DrawCurve &rhs) {
    return !(lhs == rhs);
}
