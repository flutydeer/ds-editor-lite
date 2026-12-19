#include "SpeakerMixBar.h"
#include "UI/Utils/SpeakerMixUtils.h"
#include <QCursor>
#include <QHoverEvent>
#include <QMouseEvent>
#include <utility>

SpeakerMixBar::SpeakerMixBar(QQuickItem *parent) : QQuickItem(parent) {
    constexpr int preferredTrackHeight = 40;
    setImplicitSize(300, preferredTrackHeight + 2 * trackInset());
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);

    setFocusPolicy(Qt::StrongFocus);
    connect(this, &QQuickItem::widthChanged, this, &SpeakerMixBar::segmentsChanged);
    connect(this, &QQuickItem::heightChanged, this, &SpeakerMixBar::segmentsChanged);
}

void SpeakerMixBar::setSources(QList<Source> sources, const QVector<double> &values) {
    m_sources = std::move(sources);
    if (values == m_values)
        emit segmentsChanged();
    else
        setDoubleValues(values);
}

void SpeakerMixBar::setDoubleValues(const QVector<double> &values) {
    m_values = SpeakerMixUtils::normalizeFullWeights(values, 100.0);
    updateDividers();
    emit segmentsChanged();
}

QVector<int> SpeakerMixBar::getValues() const {
    return SpeakerMixUtils::fullWeightsToPercentages(m_values, 100.0);
}

QVector<double> SpeakerMixBar::getDoubleValues() const {
    return m_values;
}

int SpeakerMixBar::trackWidth() const {
    return qMax(0, qRound(width()) - 2 * trackInset());
}

int SpeakerMixBar::trackHeight() const {
    return qMax(0, qRound(height()) - 2 * trackInset());
}

QList<SpeakerMixSegment> SpeakerMixBar::segments() const {
    const auto percentages = getValues();
    QList<SpeakerMixSegment> result;
    result.reserve(m_values.size());
    for (int i = 0; i < m_values.size(); ++i) {
        const int left = valueToPixel(m_dividers[i]);
        const int right = valueToPixel(m_dividers[i + 1]);
        const auto source = m_sources.value(i);
        result.append({QRect(left, trackInset(), right - left, trackHeight()), source.color,
                       source.name, percentages.value(i), m_draggingIndex == i + 1});
    }
    return result;
}

QRect SpeakerMixBar::getHandleRect(const int dividerIndex) const {
    const int handleX = valueToPixel(m_dividers[dividerIndex]);
    return QRect(handleX - handleWidth / 2, trackInset(), handleWidth, trackHeight());
}

int SpeakerMixBar::findHandleAtPosition(const QPoint &position) const {
    for (int i = 1; i < m_dividers.size() - 1; ++i) {
        QRect handleArea = getHandleRect(i);
        handleArea.adjust(-handleTouchMargin, 0, handleTouchMargin, 0);

        if (handleArea.contains(position)) {
            return i;
        }
    }
    return -1;
}

void SpeakerMixBar::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        m_draggingIndex = findHandleAtPosition(event->pos());
        if (m_draggingIndex != -1) {
            // Record the offset between click position and handle center
            // so the handle doesn't jump to cursor on drag start.
            const int handleCenterX = valueToPixel(m_dividers[m_draggingIndex]);
            m_dragOffset = event->pos().x() - handleCenterX;
            m_dragStartValues = m_values;
            m_dragSplitResolved = false;
            setKeepMouseGrab(true);
            setCursor(Qt::SizeHorCursor);
            emit segmentsChanged();
        }
    }
}

void SpeakerMixBar::mouseMoveEvent(QMouseEvent *event) {
    if (m_draggingIndex >= 1 && m_draggingIndex < m_dividers.size() - 1) {
        // Compensate for the initial click offset so the handle stays
        // where the user grabbed it rather than jumping to cursor center.
        const int adjustedX = event->pos().x() - m_dragOffset;
        const double newValue = pixelToSnappedValue(adjustedX);

        if (!m_dragSplitResolved) {
            const int initialSplitIndex = m_draggingIndex - 1;
            const double initialValue =
                SpeakerMixUtils::cumulativeWeightAtSplit(m_dragStartValues, initialSplitIndex);
            const int dragDelta = adjustedX - valueToPixel(initialValue);
            if (dragDelta != 0) {
                m_draggingIndex = SpeakerMixUtils::resolveOverlappingSplitIndex(
                                      m_dragStartValues, initialSplitIndex, dragDelta, 100.0) +
                                  1;
                m_dragSplitResolved = true;
            }
        }

        const bool proportional = event->modifiers().testFlag(Qt::AltModifier);
        const int splitIndex = m_draggingIndex - 1;
        m_values = proportional ? SpeakerMixUtils::proportionalDragWeights(
                                      m_dragStartValues, splitIndex, newValue, 100.0)
                                : SpeakerMixUtils::adjacentDragWeights(m_dragStartValues,
                                                                       splitIndex, newValue, 100.0);
        updateDividers();

        emit segmentsChanged();
        emit valuesChanged(m_values);
    } else {
        const bool handleHovered = findHandleAtPosition(event->pos()) != -1;
        setCursor(handleHovered ? Qt::SizeHorCursor : Qt::ArrowCursor);
    }
}

void SpeakerMixBar::mouseReleaseEvent(QMouseEvent *event) {
    Q_UNUSED(event);
    mouseUngrabEvent();
}

void SpeakerMixBar::mouseUngrabEvent() {
    if (m_draggingIndex >= 0) {
        m_draggingIndex = -1;
        setKeepMouseGrab(false);
        m_dragSplitResolved = false;
        setCursor(Qt::ArrowCursor);
        emit segmentsChanged();
    }
}

void SpeakerMixBar::hoverMoveEvent(QHoverEvent *event) {
    setCursor(findHandleAtPosition(event->position().toPoint()) >= 0 ? Qt::SizeHorCursor
                                                                     : Qt::ArrowCursor);
}

void SpeakerMixBar::updateDividers() {
    m_dividers.clear();
    m_dividers.append(0);

    double accumulated = 0;
    for (const double value : m_values) {
        accumulated += value;
        m_dividers.append(accumulated);
    }
}

int SpeakerMixBar::valueToPixel(const double value) const {
    return trackInset() + qRound(trackWidth() * value / 100.0);
}

double SpeakerMixBar::pixelToSnappedValue(const int pixel) const {
    const int span = trackWidth();
    if (span <= 0)
        return 0;

    const double value = (pixel - trackInset()) * 100.0 / span;
    return SpeakerMixUtils::snapCumulativeToPercent(value, 100.0);
}
