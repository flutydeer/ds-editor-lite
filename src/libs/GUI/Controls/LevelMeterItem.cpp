#include <lite/GUI/Controls/LevelMeterItem.h>

#include <lite/GUI/Utils/VolumeUtils.h>
#include <lite/GUI/Utils/ScreenTextImage.h>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QQuickWindow>

LevelMeterItem::LevelMeterItem(QQuickItem *parent)
    : QQuickPaintedItem(parent), m_font(QGuiApplication::font()) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
    connect(this, &LevelMeterItem::surfaceUnderlayChanged, this, &QQuickItem::update);
}

void LevelMeterItem::bindTo(LevelMeterViewModel *model) {
    if (m_viewModel == model)
        return;
    if (m_viewModel)
        disconnect(m_viewModel, nullptr, this, nullptr);
    m_viewModel = model;
    if (model) {
        connect(model, &LevelMeterViewModel::levelChanged, this, &LevelMeterItem::refreshLevels);
        connect(model, &LevelMeterViewModel::peakChanged, this, &LevelMeterItem::refreshLevels);
        connect(model, &LevelMeterViewModel::clipStateChanged, this, &LevelMeterItem::refreshLevels);
        connect(model, &LevelMeterViewModel::peakValueChanged, this, &LevelMeterItem::peakValueChanged);
        connect(model, &QObject::destroyed, this, [this] {
            m_viewModel = nullptr;
            refreshLevels();
            emit viewModelChanged();
            emit peakValueChanged(peakValue());
        });
    }
    refreshLevels();
    emit viewModelChanged();
    emit peakValueChanged(peakValue());
}

void LevelMeterItem::refreshLevels() {
    if (const auto *model = m_viewModel.data()) {
        m_left = {model->levelL(), model->displayedPeakL(), model->clippedL()};
        m_right = {model->levelR(), model->displayedPeakR(), model->clippedR()};
    } else {
        m_left = {};
        m_right = {};
    }
    update();
}

LevelMeterViewModel *LevelMeterItem::viewModel() const { return m_viewModel; }

double LevelMeterItem::peakValue() const { return m_viewModel ? m_viewModel->peakValue() : -70.0; }

void LevelMeterItem::geometryChange(const QRectF &next, const QRectF &previous) {
    QQuickPaintedItem::geometryChange(next, previous);
    if (next.size() != previous.size())
        updateLayout();
}

void LevelMeterItem::updateLayout() {
    paddedRect = boundingRect().adjusted(m_padding, m_padding, -m_padding, -m_padding);
    channelWidth = (paddedRect.width() - m_spacing) / 2;
    channelTop = paddedRect.top() + m_clipIndicatorLength + m_spacing;
    channelLength = paddedRect.bottom() - channelTop;
    update();
}

void LevelMeterItem::paint(QPainter *target) {
    auto &painter = *target;
    const auto dpr = window() ? qreal(float(window()->effectiveDevicePixelRatio())) : 1;
    const auto transform = painter.deviceTransform();
    if (transform.m11() > 0 && transform.m22() > 0)
        painter.scale(dpr / transform.m11(), dpr / transform.m22());
    painter.translate(m_pixelOffset);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(m_font);
    const auto bounds = boundingRect();
    if (m_background.alpha()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_background);
        painter.drawRoundedRect(bounds, m_radius, m_radius);
    }
    if (channelWidth <= 0 || channelLength <= 0)
        return;
    const auto leftChannelLeft = paddedRect.left();
    const auto rightChannelLeft = leftChannelLeft + channelWidth + m_spacing;

    const auto leftIndicatorRect =
        QRectF(leftChannelLeft, paddedRect.top(), channelWidth, m_clipIndicatorLength);
    const auto rightIndicatorRect =
        QRectF(rightChannelLeft, paddedRect.top(), channelWidth, m_clipIndicatorLength);

    painter.fillRect(leftIndicatorRect, m_left.clipped ? m_colorClipped : m_colorDimmed);
    painter.fillRect(rightIndicatorRect, m_right.clipped ? m_colorClipped : m_colorDimmed);

    const auto leftLevelBar = QRectF(leftChannelLeft, channelTop, channelWidth, channelLength);
    const auto rightLevelBar = QRectF(rightChannelLeft, channelTop, channelWidth, channelLength);
    if (m_style == MeterStyle::Segmented) {
        drawSegmentedBar(painter, leftLevelBar, m_left.level);
        drawSegmentedBar(painter, rightLevelBar, m_right.level);
    } else if (m_style == MeterStyle::Gradient) {
        drawGradientBar(painter, leftLevelBar, m_left.level);
        drawGradientBar(painter, rightLevelBar, m_right.level);
    }
    painter.setClipRect(bounds);

    drawPeakHold(painter, leftLevelBar, m_left.peak);
    drawPeakHold(painter, rightLevelBar, m_right.peak);

    if (m_showValueWhenHover && m_mouseOnBar) {
        painter.setClipRect(bounds);

        const auto textHeight = painter.fontMetrics().height();
        const auto textRect =
            QRectF(bounds.left(), mouseY - textHeight, bounds.width(), textHeight);
        painter.setBrush(m_colorValueBack);
        painter.setPen(Qt::NoPen);
        painter.drawRect(textRect);

        QPen currentValuePen;
        currentValuePen.setColor(m_colorCurrentValue);
        currentValuePen.setWidthF(1.2);
        painter.setPen(currentValuePen);
        painter.setBrush(Qt::NoBrush);
        ScreenTextImage::drawText(painter, textRect, Qt::AlignCenter, m_currentValueText, false,
                                  m_underlay);

        const auto line = QLineF(bounds.left(), mouseY, bounds.right() - 1, mouseY);
        painter.drawLine(line);
    }
}

void LevelMeterItem::pressAt(QPointF position, Qt::MouseButton button) {
    if (button == Qt::LeftButton && position.y() <= m_clipIndicatorLength + 8)
        emit clipResetRequested();
}

void LevelMeterItem::mousePressEvent(QMouseEvent *event) {
    pressAt(event->position() + m_inputOffset, event->button());
    event->ignore();
}

void LevelMeterItem::hoverEnterEvent(QHoverEvent *event) { hoverMoveEvent(event); }

void LevelMeterItem::hoverMoveEvent(QHoverEvent *event) {
    hoverAt(event->position() + m_inputOffset);
}

void LevelMeterItem::hoverAt(QPointF position) {
    mouseY = position.y();
    m_mouseOnBar = channelLength > 0 && mouseY >= channelTop && mouseY <= channelTop + channelLength;
    if (m_mouseOnBar && m_showValueWhenHover) {
        const auto linear = 1 - (mouseY - channelTop) / channelLength;
        m_currentValueText = gainValueToString(VolumeUtils::linearTodB(linear));
    }
    update();
}

void LevelMeterItem::hoverLeaveEvent(QHoverEvent *) { leaveBar(); }

void LevelMeterItem::leaveBar() {
    if (m_mouseOnBar) {
        m_mouseOnBar = false;
        update();
    }
}

void LevelMeterItem::setBackgroundColor(const QColor &color) {
    m_background = color;
    update();
}

void LevelMeterItem::setCornerRadius(qreal radius) {
    m_radius = radius;
    update();
}

void LevelMeterItem::setPixelOffset(QPointF offset) {
    if (offset != m_pixelOffset) {
        m_pixelOffset = offset;
        update();
    }
}

void LevelMeterItem::setMeterFont(const QFont &font) {
    m_font = font;
    update();
}

void LevelMeterItem::drawSegmentedBar(QPainter &painter, const QRectF &rect,
                                  double level) const {
    const auto rectLeft = rect.left();
    const auto rectTop = rect.top();
    const auto rectWidth = rect.width();
    const auto rectHeight = rect.height();

    const auto safeLength = rectHeight * m_safeThreshold;
    const auto warnLength = rectHeight * m_warnThreshold - safeLength;

    const auto safeStart = rectTop + rectHeight - safeLength;
    const auto warnStart = rectTop + rectHeight - safeLength - warnLength;
    const auto criticalStart = rectTop;
    const auto criticalLength = rectHeight - safeLength - warnLength;

    const auto fullSafeChunk = QRectF(rectLeft, safeStart, rectWidth, safeLength);
    const auto fullWarnChunk = QRectF(rectLeft, warnStart, rectWidth, warnLength);
    const auto fullCriticalChunk = QRectF(rectLeft, criticalStart, rectWidth, criticalLength);

    if (level <= 1) {
        painter.setClipRect(rect);
        painter.fillRect(rect, m_colorDimmed);

        const auto height = rect.height() * level;
        const auto top = rect.bottom() - height;
        const auto clipRect = QRectF(rect.left(), top, rect.width(), height);
        painter.setClipRect(clipRect);
        painter.fillRect(fullSafeChunk, m_colorSafe);
        painter.fillRect(fullWarnChunk, m_colorWarn);
        painter.fillRect(fullCriticalChunk, m_colorCritical);
    } else {
        painter.fillRect(rect, m_colorClipped);
    }
}

void LevelMeterItem::drawGradientBar(QPainter &painter, const QRectF &rect, double level) const {
    painter.setClipRect(rect);
    painter.fillRect(rect, m_colorDimmed);

    if (level <= 1) {
        QLinearGradient gradient(0, 0, 0, rect.height());
        gradient.setColorAt(0, m_colorCritical);
        gradient.setColorAt(m_safeThresholdAlt, m_colorWarn);
        gradient.setColorAt(1, m_colorSafe);
        const auto height = rect.height() * level;
        const auto top = rect.bottom() - height;
        const auto clipRect = QRectF(rect.left(), top, rect.width(), height);
        painter.setClipRect(clipRect);
        painter.fillRect(rect, gradient);
    } else {
        painter.setClipRect(rect);
        painter.fillRect(rect, m_colorClipped);
    }
}

void LevelMeterItem::drawPeakHold(QPainter &painter, const QRectF &rect, double level) const {
    if (level < 0.01)
        return;

    QPen pen;
    pen.setColor(m_colorPeakHold);
    pen.setWidthF(m_peakHoldWidth);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    if (level > 1)
        level = 1;
    const auto height = rect.height() * level;
    const auto top = rect.bottom() - height;
    auto p1 = QPointF(rect.left(), top);
    auto p2 = QPointF(rect.right(), top);
    painter.drawLine({p1, p2});
}

QString LevelMeterItem::gainValueToString(const double gain) {
    if (gain <= -54.0)
        return "-∞";

    if (qAbs(gain) < 0.05)
        return QLocale().toString(0.0, 'f', 1);

    const QString absVal = QLocale().toString(qAbs(gain), 'f', 1);
    QString sign;

    if (gain > 0.05)
        sign = "+";
    else if (gain < -0.05)
        sign = "-";

    return sign + absVal;
}

double LevelMeterItem::padding() const {
    return m_padding;
}

void LevelMeterItem::setPadding(const double padding) {
    m_padding = padding;
    updateLayout();
}

double LevelMeterItem::spacing() const {
    return m_spacing;
}

void LevelMeterItem::setSpacing(const double padding) {
    m_spacing = padding;
    updateLayout();
}

double LevelMeterItem::clipIndicatorLength() const {
    return m_clipIndicatorLength;
}

void LevelMeterItem::setClipIndicatorLength(const double padding) {
    m_clipIndicatorLength = padding;
    updateLayout();
}

bool LevelMeterItem::showValueWhenHover() const {
    return m_showValueWhenHover;
}

void LevelMeterItem::setShowValueWhenHover(const bool on) {
    m_showValueWhenHover = on;
    update();
}

QColor LevelMeterItem::dimmedColor() const {
    return m_colorDimmed;
}

void LevelMeterItem::setDimmedColor(const QColor &color) {
    m_colorDimmed = color;
    update();
}

QColor LevelMeterItem::clippedColor() const {
    return m_colorClipped;
}

void LevelMeterItem::setClippedColor(const QColor &color) {
    m_colorClipped = color;
    update();
}

QColor LevelMeterItem::safeColor() const {
    return m_colorSafe;
}

void LevelMeterItem::setSafeColor(const QColor &color) {
    m_colorSafe = color;
    update();
}

QColor LevelMeterItem::warnColor() const {
    return m_colorWarn;
}

void LevelMeterItem::setWarnColor(const QColor &color) {
    m_colorWarn = color;
    update();
}

QColor LevelMeterItem::criticalColor() const {
    return m_colorCritical;
}

void LevelMeterItem::setCriticalColor(const QColor &color) {
    m_colorCritical = color;
    update();
}

QColor LevelMeterItem::currentValueColor() const {
    return m_colorCurrentValue;
}

void LevelMeterItem::setCurrentValueColor(const QColor &color) {
    m_colorCurrentValue = color;
    update();
}

QColor LevelMeterItem::peakHoldColor() const {
    return m_colorPeakHold;
}

void LevelMeterItem::setPeakHoldColor(const QColor &color) {
    m_colorPeakHold = color;
    update();
}

QColor LevelMeterItem::valueBackColor() const {
    return m_colorValueBack;
}

void LevelMeterItem::setValueBackColor(const QColor &color) {
    m_colorValueBack = color;
    update();
}
