#include "SpeakerMixBar.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Utils/SpeakerMixUtils.h"
#include <QCursor>
#include <QHoverEvent>
#include <QMouseEvent>
#include <cmath>

SpeakerMixBar::SpeakerMixBar(QQuickItem *parent)
    : QQuickItem(parent), m_draggingIndex(-1), m_dragOffset(0), m_isDragging(false),
      m_dragSplitResolved(false), m_readOnly(false) {
    setImplicitSize(300, m_trackHeight + 2 * m_margin);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);

    m_values = {100};
    m_labels = {"default"};
    m_segmentColors = {AppColorPalette::instance()->baseColor(0)};
    updateDividers();

    setFocusPolicy(Qt::StrongFocus);
    connect(this, &QQuickItem::widthChanged, this, &SpeakerMixBar::segmentsChanged);
}

void SpeakerMixBar::setValues(const QVector<int> &values) {
    QVector<double> doubleValues;
    doubleValues.reserve(values.size());
    for (const int value : values)
        doubleValues.append(value);
    setInternalValues(doubleValues);
}

void SpeakerMixBar::setDoubleValues(const QVector<double> &values) {
    setInternalValues(values);
}

void SpeakerMixBar::setLabels(const QVector<QString> &labels) {
    m_labels = labels;
    emit segmentsChanged();
}

void SpeakerMixBar::setSegmentColors(const QVector<QColor> &colors) {
    m_segmentColors =
        colors.isEmpty() ? QVector<QColor>{AppColorPalette::instance()->baseColor(0)} : colors;
    emit segmentsChanged();
}

QVector<int> SpeakerMixBar::getValues() const {
    return roundedValues();
}

QVector<double> SpeakerMixBar::getDoubleValues() const {
    return m_values;
}

void SpeakerMixBar::setReadOnly(const bool readOnly) {
    if (m_readOnly == readOnly)
        return;

    m_readOnly = readOnly;
    if (m_readOnly) {
        setKeepMouseGrab(false);
        m_isDragging = false;
        m_draggingIndex = -1;
        m_dragSplitResolved = false;
        unsetCursor();
    }
    emit segmentsChanged();
}

bool SpeakerMixBar::isReadOnly() const {
    return m_readOnly;
}

QList<SpeakerMixSegment> SpeakerMixBar::segments() const {
    const auto percentages = roundedValues();
    QList<SpeakerMixSegment> result;
    result.reserve(m_values.size());
    for (int i = 0; i < m_values.size(); ++i) {
        const int left = valueToPixel(m_dividers[i]);
        const int right = valueToPixel(m_dividers[i + 1]);
        result.append({QRect(left, m_margin, right - left, m_trackHeight),
                       m_segmentColors[i % m_segmentColors.size()], m_labels.value(i),
                       percentages.value(i), m_draggingIndex == i + 1});
    }
    return result;
}

QRect SpeakerMixBar::getHandleRect(const int dividerIndex) const {
    const int handleX = valueToPixel(m_dividers[dividerIndex]);
    return QRect(handleX - m_handleWidth / 2, m_margin, m_handleWidth, m_trackHeight);
}

int SpeakerMixBar::findHandleAtPosition(const QPoint &position) const {
    for (int i = 1; i < m_dividers.size() - 1; ++i) {
        QRect handleArea = getHandleRect(i);
        handleArea.adjust(-m_handleTouchMargin, 0, m_handleTouchMargin, 0);

        if (handleArea.contains(position)) {
            return i;
        }
    }
    return -1;
}

void SpeakerMixBar::mousePressEvent(QMouseEvent *event) {
    if (m_readOnly) {
        event->ignore();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        m_draggingIndex = findHandleAtPosition(event->pos());
        if (m_draggingIndex != -1) {
            m_isDragging = true;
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
    if (m_readOnly) {
        unsetCursor();
        return;
    }

    if (m_isDragging && m_draggingIndex >= 1 && m_draggingIndex < m_dividers.size() - 1) {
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
    if (m_isDragging) {
        m_isDragging = false;
        m_draggingIndex = -1;
        setKeepMouseGrab(false);
        m_dragSplitResolved = false;
        setCursor(Qt::ArrowCursor);
        emit segmentsChanged();
    }
}

void SpeakerMixBar::hoverMoveEvent(QHoverEvent *event) {
    setCursor(!m_readOnly && findHandleAtPosition(event->position().toPoint()) >= 0
                  ? Qt::SizeHorCursor : Qt::ArrowCursor);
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

void SpeakerMixBar::setInternalValues(const QVector<double> &values) {
    m_values = SpeakerMixUtils::normalizeFullWeights(values, 100.0);
    updateDividers();
    emit segmentsChanged();
}

QVector<int> SpeakerMixBar::roundedValues() const {
    return SpeakerMixUtils::fullWeightsToPercentages(m_values, 100.0);
}

int SpeakerMixBar::valueToPixel(const double value) const {
    return m_margin + static_cast<int>(std::lround((width() - 2 * m_margin) * value / 100.0));
}

double SpeakerMixBar::pixelToSnappedValue(const int pixel) const {
    const int trackWidth = width() - 2 * m_margin;
    if (trackWidth <= 0)
        return 0;

    const double value = (pixel - m_margin) * 100.0 / trackWidth;
    return SpeakerMixUtils::snapCumulativeToPercent(value, 100.0);
}
