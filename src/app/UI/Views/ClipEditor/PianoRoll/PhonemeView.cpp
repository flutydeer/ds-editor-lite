#include "PhonemeView.h"

#include "PhonemeItem.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"

#include <lite/GUI/Controls/ToolTip.h>

#include <QMouseEvent>

PhonemeView::PhonemeView(QWidget *parent) : QQuickWidget(parent), m_item(new PhonemeItem) {
    setObjectName(QStringLiteral("PhonemeView"));
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setClearColor(Qt::transparent);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_presentation = new QuickWidgetPresentation(*this, *m_item);
    observeQuickWidgetOrigin(*this, *m_item, [this](QPointF origin) {
        if (!m_presentation->isExternal())
            m_item->setViewportOrigin(origin);
    });
    m_item->setLaneFont(font());
    m_item->setAcceptHoverEvents(false);
    connect(m_item, &PhonemeItem::wheelHorScale, this, &PhonemeView::wheelHorScale);
    connect(m_item, &PhonemeItem::wheelHorScroll, this, &PhonemeView::wheelHorScroll);
    connect(m_item, &PhonemeItem::waveformReady, this, &PhonemeView::waveformReady);
    connect(m_item, &PhonemeItem::durationHintChanged, this,
            [this](int ms, const QPoint &position) {
                const auto text = QStringLiteral("%1 ms").arg(ms);
                if (!m_tooltip) {
                    m_tooltip = new ToolTip(text, this);
                    m_tooltip->setAnimationEnabled(false);
                    m_tooltip->showAbovePointer(position);
                } else {
                    m_tooltip->setTitle(text);
                    m_tooltip->moveAbovePointer(position);
                }
            });
    connect(m_item, &PhonemeItem::durationHintHidden, this, [this] {
        if (m_tooltip) {
            m_tooltip->hideImmediately();
            m_tooltip->deleteLater();
            m_tooltip = nullptr;
        }
    });
}

PhonemeView::~PhonemeView() {
    m_item->cancelDrag();
    disconnect(m_item, nullptr, this, nullptr);
}

void PhonemeView::attachQuickPresentation(QQuickItem *slot) {
    m_item->cancelDrag();
    m_item->clearHover();
    m_presentation->attach(slot);
    m_item->setViewportOrigin(slot ? QPointF() : mapTo(window(), QPointF()));
    m_item->setAcceptHoverEvents(slot != nullptr);
}

bool PhonemeView::event(QEvent *event) {
    if (m_presentation && !m_presentation->isExternal()) {
        if (event->type() == QEvent::Hide) {
            m_item->cancelDrag();
            m_item->clearHover();
        } else if (event->type() == QEvent::Leave) {
            m_item->clearHover();
            unsetCursor();
        } else if (event->type() == QEvent::MouseMove) {
            m_item->hoverAt(static_cast<QMouseEvent *>(event)->position());
            setCursor(m_item->cursor());
        }
    }
    const bool handled = QQuickWidget::event(event);
    if (event->type() == QEvent::FontChange)
        m_item->setLaneFont(font());
    return handled;
}

void PhonemeView::setDataContext(SingingClip *clip) {
    m_item->setDataContext(clip);
}

void PhonemeView::setTrackColorIndex(int index) {
    m_item->setTrackColorIndex(index);
}

void PhonemeView::setTimeRange(double startTick, double endTick) {
    m_item->setTimeRange(startTick, endTick);
}

void PhonemeView::setPosition(double tick) {
    m_item->setPlaybackPosition(tick);
}

void PhonemeView::setLastPosition(double tick) {
    m_item->setLastPosition(tick);
}

QColor PhonemeView::hintTextColor() const {
    return m_item->hintTextColor();
}

void PhonemeView::setHintTextColor(const QColor &color) {
    m_item->setHintTextColor(color);
}

QColor PhonemeView::textColor() const {
    return m_item->textColor();
}

void PhonemeView::setTextColor(const QColor &color) {
    m_item->setTextColor(color);
}

QColor PhonemeView::positionLineColor() const {
    return m_item->positionLineColor();
}

void PhonemeView::setPositionLineColor(const QColor &color) {
    m_item->setPositionLineColor(color);
}

QColor PhonemeView::lastPositionLineColor() const {
    return m_item->lastPositionLineColor();
}

void PhonemeView::setLastPositionLineColor(const QColor &color) {
    m_item->setLastPositionLineColor(color);
}

QColor PhonemeView::noteBoundaryColor() const {
    return m_item->noteBoundaryColor();
}

void PhonemeView::setNoteBoundaryColor(const QColor &color) {
    m_item->setNoteBoundaryColor(color);
}

QColor PhonemeView::waveformColor() const {
    return m_item->waveformColor();
}

void PhonemeView::setWaveformColor(const QColor &color) {
    m_item->setWaveformColor(color);
}
