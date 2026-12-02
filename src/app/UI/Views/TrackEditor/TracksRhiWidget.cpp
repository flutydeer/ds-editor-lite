#include "TracksRhiWidget.h"

#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Views/Common/EditorRhiScrollBarController.h"
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMouseEvent>
#include <QQuickWindow>

TracksRhiWidget::TracksRhiWidget(QWidget *parent)
    : EditorRhiWidget(QStringLiteral("TracksRhi"),
                      new TrackCanvasItem(nullptr, TrackCanvasItem::ThemeSource::HostProperties),
                      parent),
      m_canvas(static_cast<TrackCanvasItem *>(canvasItem())),
      m_scrollBars(new EditorRhiScrollBarController(this, this)) {
    setObjectName(QStringLiteral("TracksRhiWidget"));
    setMouseTracking(true);
    setAcceptDrops(true);
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAttribute(Qt::WA_TouchPadAcceptSingleTouchEvents);
    m_canvas->setCanvasFont(font());
    m_canvas->setPresentationEnabled(isVisible());
    observeQuickWidgetOrigin(*this, *m_canvas,
                             [this](QPointF origin) { m_canvas->setRasterOrigin(origin); });
    connect(m_canvas, &TrackCanvasItem::scaleChanged, this,
            &TracksRhiWidget::scaleChanged);
    connect(m_canvas, &TrackCanvasItem::visibleRectChanged, this,
            &TracksRhiWidget::visibleRectChanged);
    connect(m_canvas, &TrackCanvasItem::sizeChanged, this,
            &TracksRhiWidget::sizeChanged);
    connect(m_canvas, &TrackCanvasItem::timeRangeChanged, this,
            &TracksRhiWidget::timeRangeChanged);
    connect(m_canvas, &TrackCanvasItem::verticalOffsetChanged, this,
            &TracksRhiWidget::verticalOffsetChanged);
    connect(m_canvas, &TrackCanvasItem::setPositionTriggered, this,
            &TracksRhiWidget::setPositionTriggered);
    connect(m_canvas, &TrackCanvasItem::contextMenuRequested, this,
            &TracksRhiWidget::contextMenuRequested);
    connect(m_canvas, &TrackCanvasItem::autoPageTurnAvailabilityChanged, this,
            &TracksRhiWidget::autoPageTurnAvailabilityChanged);
    connect(m_canvas, &TrackCanvasItem::externalDropRequested, this,
            &TracksRhiWidget::externalDropRequested);
    const auto updateBars = [this] {
        m_scrollBars->setMetrics(m_canvas->scrollContentSize(), m_canvas->scrollOffset(),
                                 m_canvas->scrollSteps());
    };
    connect(m_canvas, &TrackCanvasItem::scrollMetricsChanged, this, updateBars);
    connect(m_scrollBars, &EditorRhiScrollBarController::offsetChangeRequested, m_canvas,
            &TrackCanvasItem::setScrollOffset);
    updateBars();
}

bool TracksRhiWidget::event(QEvent *event) {
    switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::RightButton && !m_canvas->inlineEditorContains(mouse->position())) {
                // The desktop window delivers its own context-menu event after the right click.
                QCoreApplication::sendEvent(m_canvas, event);
                return true;
            }
            break;
        }
        case QEvent::NativeGesture:
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd:
        case QEvent::TouchCancel:
        case QEvent::TabletPress:
        case QEvent::TabletMove:
        case QEvent::TabletRelease:
            if (m_canvas->routePointerInput(event))
                return true;
            break;
        case QEvent::ContextMenu:
            event->ignore();
            QCoreApplication::sendEvent(quickWindow(), event);
            if (event->isAccepted())
                return true;
            break;
        case QEvent::Show:
        case QEvent::Hide:
            m_canvas->setPresentationEnabled(event->type() == QEvent::Show);
            break;
        case QEvent::WindowDeactivate:
            m_canvas->interruptNavigation();
            break;
        case QEvent::FontChange:
            m_canvas->setCanvasFont(font());
            break;
        case QEvent::LanguageChange:
            m_canvas->requestSnapshot();
            break;
        default:
            break;
    }
    return EditorRhiWidget::event(event);
}

void TracksRhiWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (m_canvas->inlineEditorContains(event->position()))
        QQuickWidget::mouseDoubleClickEvent(event);
    else
        QCoreApplication::sendEvent(m_canvas, event);
}

void TracksRhiWidget::dragEnterEvent(QDragEnterEvent *event) {
    event->ignore();
    QCoreApplication::sendEvent(m_canvas, event);
}

void TracksRhiWidget::dragMoveEvent(QDragMoveEvent *event) {
    event->ignore();
    QCoreApplication::sendEvent(m_canvas, event);
}

void TracksRhiWidget::dragLeaveEvent(QDragLeaveEvent *event) {
    event->ignore();
    QCoreApplication::sendEvent(m_canvas, event);
}

void TracksRhiWidget::dropEvent(QDropEvent *event) {
    event->ignore();
    QCoreApplication::sendEvent(m_canvas, event);
}

TrackPanelViewState TracksRhiWidget::viewState() const {
    return m_canvas->viewState();
}

bool TracksRhiWidget::centerAt(double tick, double trackIndex) {
    return m_canvas->centerAt(tick, trackIndex);
}

bool TracksRhiWidget::setViewScale(double horizontalScale, double verticalScale) {
    return m_canvas->setViewScale(horizontalScale, verticalScale);
}

HistoryFocusVisibility TracksRhiWidget::focusVisibility(const HistoryFocus &focus) const {
    return m_canvas->focusVisibility(focus);
}

bool TracksRhiWidget::revealFocus(const HistoryFocus &focus, bool animated) {
    return m_canvas->revealFocus(focus, animated);
}

QRectF TracksRhiWidget::logicalVisibleRect() const {
    return m_canvas->logicalVisibleRect();
}

double TracksRhiWidget::scaleX() const {
    return m_canvas->scaleX();
}

double TracksRhiWidget::scaleY() const {
    return m_canvas->scaleY();
}

double TracksRhiWidget::startTick() const {
    return m_canvas->startTick();
}

double TracksRhiWidget::endTick() const {
    return m_canvas->endTick();
}

void TracksRhiWidget::setLeftMarginPx(double px) {
    m_canvas->setLeftMarginPx(px);
}

void TracksRhiWidget::showTrackPastePreview(const TrackPastePreviewData &data, int previewTick,
                                          int baseTrackIndex) {
    m_canvas->showTrackPastePreview(data, previewTick, baseTrackIndex);
}

void TracksRhiWidget::clearTrackPastePreview() {
    m_canvas->clearTrackPastePreview();
}

void TracksRhiWidget::showTrackSplitPreview(const TrackSplitPreviewData &data) {
    m_canvas->showTrackSplitPreview(data);
}

void TracksRhiWidget::clearTrackSplitPreview() {
    m_canvas->clearTrackSplitPreview();
}

int TracksRhiWidget::snapStep(int tick) const {
    return m_canvas->snapStep(tick);
}

void TracksRhiWidget::finishClipTitleEditing() {
    m_canvas->finishClipTitleEditing();
}

void TracksRhiWidget::cancelClipTitleEditing() {
    m_canvas->cancelClipTitleEditing();
}

void TracksRhiWidget::setSceneLength(int tick) {
    m_canvas->setSceneLength(tick);
}

void TracksRhiWidget::setPlaybackPosition(double tick) {
    m_canvas->setPlaybackPosition(tick);
}

void TracksRhiWidget::setLastPlaybackPosition(double tick) {
    m_canvas->setLastPlaybackPosition(tick);
}

void TracksRhiWidget::setAutoPageTurn(bool enabled) {
    m_canvas->setAutoPageTurn(enabled);
}

void TracksRhiWidget::onWheelHorScale(QWheelEvent *event) {
    m_canvas->onWheelHorScale(event);
}

void TracksRhiWidget::onWheelVerScale(QWheelEvent *event) {
    m_canvas->onWheelVerScale(event);
}

void TracksRhiWidget::onWheelHorScroll(QWheelEvent *event) {
    m_canvas->onWheelHorScroll(event);
}

void TracksRhiWidget::onWheelVerScroll(QWheelEvent *event) {
    m_canvas->onWheelVerScroll(event);
}

void TracksRhiWidget::setVerticalOffset(double value) {
    m_canvas->setVerticalOffset(value);
}

void TracksRhiWidget::scheduleSnapshot() {
    m_canvas->scheduleSnapshot();
}
