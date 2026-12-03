#include <lite/GUI/Controls/LevelMeter.h>
#include <lite/GUI/Controls/LevelMeterItem.h>
#include <lite/GUI/Utils/QuickWidgetOrigin.h>
#include <QEvent>
#include <QHoverEvent>
#include <QMouseEvent>

LevelMeter::LevelMeter(QWidget *parent) : QQuickWidget(parent), m_item(new LevelMeterItem) {
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setClearColor(Qt::transparent);
    setContent({}, nullptr, m_item);
    addQuickWidgetBackground(*this, *m_item);
    m_item->setMeterFont(font());
    connect(m_item, &LevelMeterItem::peakValueChanged, this, &LevelMeter::peakValueChanged);
    connect(m_item, &LevelMeterItem::clipResetRequested, this, &LevelMeter::clipResetRequested);
}

void LevelMeter::bindTo(LevelMeterViewModel *model) { m_item->bindTo(model); }
LevelMeterViewModel *LevelMeter::viewModel() const { return m_item->viewModel(); }
double LevelMeter::peakValue() const { return m_item->peakValue(); }

bool LevelMeter::event(QEvent *event) {
    if (m_item) {
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove)
            m_item->hoverAt(static_cast<QHoverEvent *>(event)->position());
        else if (event->type() == QEvent::HoverLeave || event->type() == QEvent::Leave)
            m_item->leaveBar();
    }
    return QQuickWidget::event(event);
}

void LevelMeter::mousePressEvent(QMouseEvent *event) {
    m_item->pressAt(event->position(), event->button());
    event->ignore();
}

void LevelMeter::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange && m_item)
        m_item->setMeterFont(font());
}

double LevelMeter::padding() const { return m_item->padding(); }
void LevelMeter::setPadding(const double value) { m_item->setPadding(value); }

double LevelMeter::spacing() const { return m_item->spacing(); }
void LevelMeter::setSpacing(const double value) { m_item->setSpacing(value); }

double LevelMeter::clipIndicatorLength() const { return m_item->clipIndicatorLength(); }
void LevelMeter::setClipIndicatorLength(const double value) { m_item->setClipIndicatorLength(value); }

bool LevelMeter::showValueWhenHover() const { return m_item->showValueWhenHover(); }
void LevelMeter::setShowValueWhenHover(const bool value) { m_item->setShowValueWhenHover(value); }

QColor LevelMeter::dimmedColor() const { return m_item->dimmedColor(); }
void LevelMeter::setDimmedColor(const QColor &value) { m_item->setDimmedColor(value); }

QColor LevelMeter::clippedColor() const { return m_item->clippedColor(); }
void LevelMeter::setClippedColor(const QColor &value) { m_item->setClippedColor(value); }

QColor LevelMeter::safeColor() const { return m_item->safeColor(); }
void LevelMeter::setSafeColor(const QColor &value) { m_item->setSafeColor(value); }

QColor LevelMeter::warnColor() const { return m_item->warnColor(); }
void LevelMeter::setWarnColor(const QColor &value) { m_item->setWarnColor(value); }

QColor LevelMeter::criticalColor() const { return m_item->criticalColor(); }
void LevelMeter::setCriticalColor(const QColor &value) { m_item->setCriticalColor(value); }

QColor LevelMeter::currentValueColor() const { return m_item->currentValueColor(); }
void LevelMeter::setCurrentValueColor(const QColor &value) { m_item->setCurrentValueColor(value); }

QColor LevelMeter::peakHoldColor() const { return m_item->peakHoldColor(); }
void LevelMeter::setPeakHoldColor(const QColor &value) { m_item->setPeakHoldColor(value); }

QColor LevelMeter::valueBackColor() const { return m_item->valueBackColor(); }
void LevelMeter::setValueBackColor(const QColor &value) { m_item->setValueBackColor(value); }

QColor LevelMeter::backgroundColor() const { return m_item->backgroundColor(); }
void LevelMeter::setBackgroundColor(const QColor &value) { m_item->setBackgroundColor(value); }

qreal LevelMeter::cornerRadius() const { return m_item->cornerRadius(); }
void LevelMeter::setCornerRadius(const qreal value) { m_item->setCornerRadius(value); }
