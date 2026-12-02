#include "AudioViewRhiWidget.h"

#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Views/Common/EditorRhiScrollBarController.h"
#include <QNativeGestureEvent>
#include <algorithm>

AudioViewRhiWidget::AudioViewRhiWidget(QWidget *parent)
    : EditorRhiWidget(QStringLiteral("AudioViewRhi"),
                      new AudioCanvasItem(nullptr, AudioCanvasItem::ThemeSource::HostProperties),
                      parent),
      m_item(static_cast<AudioCanvasItem *>(canvasItem())),
      m_scrollBars(new EditorRhiScrollBarController(this, this)) {
    setObjectName(QStringLiteral("AudioViewRhiWidget"));
    setAttribute(Qt::WA_AcceptTouchEvents);
    m_item->setCanvasFont(font());
    m_item->setPresentationEnabled(isVisible());
    observeQuickWidgetOrigin(*this, *m_item,
                             [this](QPointF origin) { m_item->setRasterOrigin(origin); });
    connect(m_item, &AudioCanvasItem::timeRangeChanged, this, &AudioViewRhiWidget::timeRangeChanged);
    connect(m_item, &AudioCanvasItem::scaleChanged, this, &AudioViewRhiWidget::scaleChanged);
    connect(m_item, &AudioCanvasItem::horizontalBarValueChanged, this,
            &AudioViewRhiWidget::horizontalBarValueChanged);
    connect(this, &EditorRhiWidget::backendFailed, this,
            [this](const QString &) { emit backendUnavailable(); });
    const auto updateBars = [this] {
        m_scrollBars->setMetrics(m_item->scrollContentSize(), m_item->scrollOffset(),
                                 QSizeF(std::max(1, width() / 10), std::max(1, height() / 10)));
    };
    connect(m_item, &AudioCanvasItem::scrollMetricsChanged, this, updateBars);
    connect(m_scrollBars, &EditorRhiScrollBarController::offsetChangeRequested, this,
            [this](const QPointF &offset) { m_item->setHorizontalBarValue(qRound(offset.x())); });
    updateBars();
}

bool AudioViewRhiWidget::event(QEvent *event) {
    switch (event->type()) {
        case QEvent::NativeGesture:
            if (m_item->routeNativeGesture(static_cast<QNativeGestureEvent *>(event))) {
                event->accept();
                return true;
            }
            break;
        case QEvent::WindowDeactivate:
            m_item->cancelNavigation();
            break;
        case QEvent::FontChange:
            m_item->setCanvasFont(font());
            break;
        case QEvent::LanguageChange:
            m_item->requestSnapshot();
            break;
        case QEvent::Show:
        case QEvent::Hide:
            m_item->setPresentationEnabled(event->type() == QEvent::Show);
            break;
        default:
            break;
    }
    return EditorRhiWidget::event(event);
}

void AudioViewRhiWidget::setContent(const AudioViewContent &content) {
    m_item->setContent(content);
}

const AudioViewContent &AudioViewRhiWidget::content() const {
    return m_item->content();
}

double AudioViewRhiWidget::startTick() const {
    return m_item->startTick();
}

double AudioViewRhiWidget::endTick() const {
    return m_item->endTick();
}

double AudioViewRhiWidget::viewCenterTick() const {
    return m_item->viewCenterTick();
}

double AudioViewRhiWidget::scaleX() const {
    return m_item->scaleX();
}

int AudioViewRhiWidget::horizontalBarValue() const {
    return m_item->horizontalBarValue();
}

bool AudioViewRhiWidget::centerAt(double center) {
    return m_item->centerAt(center);
}

bool AudioViewRhiWidget::setTimeViewport(double center, double horizontalScale) {
    return m_item->setTimeViewport(center, horizontalScale);
}

void AudioViewRhiWidget::positionViewportAtContent() {
    m_item->positionViewportAtContent();
}

void AudioViewRhiWidget::setHorizontalBarValue(int value) {
    m_item->setHorizontalBarValue(value);
}

void AudioViewRhiWidget::setPlaybackPosition(double tick) {
    m_item->setPlaybackPosition(tick);
}

void AudioViewRhiWidget::setLastPlaybackPosition(double tick) {
    m_item->setLastPlaybackPosition(tick);
}

void AudioViewRhiWidget::onWheelHorScale(QWheelEvent *event) {
    m_item->onWheelHorScale(event);
}

void AudioViewRhiWidget::onWheelHorScroll(QWheelEvent *event) {
    m_item->onWheelHorScroll(event);
}

QColor AudioViewRhiWidget::laneBackgroundColor() const {
    return m_item->laneBackgroundColor();
}

void AudioViewRhiWidget::setLaneBackgroundColor(const QColor &color) {
    m_item->setLaneBackgroundColor(color);
}

QColor AudioViewRhiWidget::laneSeparatorColor() const {
    return m_item->laneSeparatorColor();
}

void AudioViewRhiWidget::setLaneSeparatorColor(const QColor &color) {
    m_item->setLaneSeparatorColor(color);
}

QColor AudioViewRhiWidget::waveformCenterLineColor() const {
    return m_item->waveformCenterLineColor();
}

void AudioViewRhiWidget::setWaveformCenterLineColor(const QColor &color) {
    m_item->setWaveformCenterLineColor(color);
}

QColor AudioViewRhiWidget::clipRangeOverlayColor() const {
    return m_item->clipRangeOverlayColor();
}

void AudioViewRhiWidget::setClipRangeOverlayColor(const QColor &color) {
    m_item->setClipRangeOverlayColor(color);
}

QColor AudioViewRhiWidget::barLineColor() const {
    return m_item->barLineColor();
}

void AudioViewRhiWidget::setBarLineColor(const QColor &color) {
    m_item->setBarLineColor(color);
}

QColor AudioViewRhiWidget::beatLineColor() const {
    return m_item->beatLineColor();
}

void AudioViewRhiWidget::setBeatLineColor(const QColor &color) {
    m_item->setBeatLineColor(color);
}

QColor AudioViewRhiWidget::commonLineColor() const {
    return m_item->commonLineColor();
}

void AudioViewRhiWidget::setCommonLineColor(const QColor &color) {
    m_item->setCommonLineColor(color);
}

QColor AudioViewRhiWidget::playPosIndicatorColor() const {
    return m_item->playPosIndicatorColor();
}

void AudioViewRhiWidget::setPlayPosIndicatorColor(const QColor &color) {
    m_item->setPlayPosIndicatorColor(color);
}

QColor AudioViewRhiWidget::lastPlayPosIndicatorColor() const {
    return m_item->lastPlayPosIndicatorColor();
}

void AudioViewRhiWidget::setLastPlayPosIndicatorColor(const QColor &color) {
    m_item->setLastPlayPosIndicatorColor(color);
}

QColor AudioViewRhiWidget::emptyViewBackgroundColor() const {
    return m_item->emptyViewBackgroundColor();
}

void AudioViewRhiWidget::setEmptyViewBackgroundColor(const QColor &color) {
    m_item->setEmptyViewBackgroundColor(color);
}
