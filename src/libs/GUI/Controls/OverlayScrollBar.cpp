#include <lite/GUI/Controls/OverlayScrollBar.h>
#include <lite/GUI/Controls/Menu.h>

#include <QAbstractScrollArea>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QPainter>
#include <QPoint>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTimer>

OverlayScrollBar::OverlayScrollBar(Qt::Orientation orientation, QWidget *parent)
    : QScrollBar(orientation, parent), OverlayScrollBarVisual(this, [this] { update(); }) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_Hover);
    if (orientation == Qt::Horizontal)
        setFixedHeight(thickness);
    else
        setFixedWidth(thickness);

    connect(this, &QScrollBar::sliderPressed, this, [this] { setHandlePressed(true); });
    connect(this, &QScrollBar::sliderReleased, this, [this] { setHandlePressed(false); });
}

OverlayScrollBar::~OverlayScrollBar() {
    if (m_applicationFilterInstalled)
        QCoreApplication::instance()->removeEventFilter(this);
}

void OverlayScrollBar::attachTo(QAbstractScrollArea *scrollArea) {
    const bool horizontal = orientation() == Qt::Horizontal;
    if (horizontal)
        scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    else
        scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *source = horizontal ? scrollArea->horizontalScrollBar() : scrollArea->verticalScrollBar();

    // Qt's QGraphicsViewPrivate::recalculateContentSize() calls setRange(),
    // which emits rangeChanged synchronously, and only AFTER that emission
    // assigns the new pageStep/singleStep (which emit no signal of their own).
    // A direct handler reading source->pageStep() inside rangeChanged would
    // therefore always latch the PREVIOUS pageStep - the QScrollBar default 10
    // on the very first recompute, collapsing the handle to minimum length and
    // leaving it at mid-track (the start-of-app scrollbar bug; only the next
    // range change, e.g. a zoom, fixed it). Copy the steps with a queued
    // connection so the read happens after the emitter's stack unwinds.
    connect(source, &QScrollBar::rangeChanged, this, [this](int min, int max) {
        setRange(min, max);
        setVisible(m_rangeVisible && max > 0);
        updatePosition();
    });
    connect(
        source, &QScrollBar::rangeChanged, this,
        [this, source](int, int) {
            setPageStep(source->pageStep());
            setSingleStep(source->singleStep());
        },
        Qt::QueuedConnection);
    connect(source, &QScrollBar::valueChanged, this, &QScrollBar::setValue);
    connect(source, &QScrollBar::valueChanged, this, [this] { showActivity(); });
    connect(this, &QScrollBar::valueChanged, source, &QScrollBar::setValue);

    setRange(source->minimum(), source->maximum());
    setPageStep(source->pageStep());
    setSingleStep(source->singleStep());
    setVisible(m_rangeVisible && source->maximum() > 0);

    // Mouse tracking on the viewport keeps buttonless MouseMove flowing to the
    // event filter; moves swallowed by child widgets are covered by the
    // application-level filter installed in setViewport().
    setViewport(scrollArea->viewport());
}

void OverlayScrollBar::attachToViewport(QWidget *viewport) {
    setViewport(viewport);
    connect(this, &QScrollBar::rangeChanged, this, [this](int, const int maximum) {
        setVisible(m_rangeVisible && maximum > 0);
        updatePosition();
        if (maximum > 0)
            showActivity();
    });
    connect(this, &QScrollBar::valueChanged, this, [this] { showActivity(); });
    setVisible(m_rangeVisible && maximum() > 0);
}

void OverlayScrollBar::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    paintHandle(painter, orientation(), size(), minimum(), maximum(), pageStep(), value());
}

void OverlayScrollBar::contextMenuEvent(QContextMenuEvent *event) {
    if (!style()->styleHint(QStyle::SH_ScrollBar_ContextMenu, nullptr, this)) {
        QScrollBar::contextMenuEvent(event);
        return;
    }

    const bool horizontal = orientation() == Qt::Horizontal;
    Menu menu(this);

    auto *actScrollHere = menu.addAction(tr("Scroll here"));
    menu.addSeparator();
    auto *actTop = menu.addAction(horizontal ? tr("Left edge") : tr("Top"));
    auto *actBottom = menu.addAction(horizontal ? tr("Right edge") : tr("Bottom"));
    menu.addSeparator();
    auto *actPageUp = menu.addAction(horizontal ? tr("Page left") : tr("Page up"));
    auto *actPageDown = menu.addAction(horizontal ? tr("Page right") : tr("Page down"));
    menu.addSeparator();
    auto *actScrollUp = menu.addAction(horizontal ? tr("Scroll left") : tr("Scroll up"));
    auto *actScrollDown = menu.addAction(horizontal ? tr("Scroll right") : tr("Scroll down"));

    auto *selected = menu.exec(event->globalPos());
    if (!selected) {
        // dismissed
    } else if (selected == actScrollHere) {
        setValue(pixelPosToRangeValue(horizontal ? event->pos().x() : event->pos().y()));
    } else if (selected == actTop) {
        triggerAction(QAbstractSlider::SliderToMinimum);
    } else if (selected == actBottom) {
        triggerAction(QAbstractSlider::SliderToMaximum);
    } else if (selected == actPageUp) {
        triggerAction(QAbstractSlider::SliderPageStepSub);
    } else if (selected == actPageDown) {
        triggerAction(QAbstractSlider::SliderPageStepAdd);
    } else if (selected == actScrollUp) {
        triggerAction(QAbstractSlider::SliderSingleStepSub);
    } else if (selected == actScrollDown) {
        triggerAction(QAbstractSlider::SliderSingleStepAdd);
    }
    event->accept();
}

int OverlayScrollBar::pixelPosToRangeValue(int pos) const {
    QStyleOptionSlider opt;
    initStyleOption(&opt);
    const QRect grooveRect =
        style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarGroove, this);
    const QRect sliderRect =
        style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarSlider, this);
    int sliderMin, sliderMax, sliderLength;
    if (orientation() == Qt::Horizontal) {
        sliderLength = sliderRect.width();
        sliderMin = grooveRect.x();
        sliderMax = grooveRect.right() - sliderLength + 1;
        if (layoutDirection() == Qt::RightToLeft)
            opt.upsideDown = !opt.upsideDown;
    } else {
        sliderLength = sliderRect.height();
        sliderMin = grooveRect.y();
        sliderMax = grooveRect.bottom() - sliderLength + 1;
    }
    return QStyle::sliderValueFromPosition(minimum(), maximum(), pos - sliderMin,
                                           sliderMax - sliderMin, opt.upsideDown);
}

void OverlayScrollBar::enterEvent(QEnterEvent *) {
    setHovered(true);
}

void OverlayScrollBar::leaveEvent(QEvent *) {
    setHovered(false);
}

bool OverlayScrollBar::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_geometryHost && event->type() == QEvent::Resize) {
        updatePosition();
    } else if (watched == m_viewport && event->type() == QEvent::Resize) {
        updatePosition();
    }
    switch (event->type()) {
        // This filter doubles as the application-level filter installed in
        // setViewport(): refresh the auto-hide countdown on every pointer move
        // inside the viewport subtree. Buttonless MouseMove is delivered only
        // to the deepest widget (and only when it tracks the mouse), and child
        // widgets may consume it, so no single widget can be watched instead.
        // Pointer moves over other windows - of this app or any other - never
        // reach here, unlike the QCursor::pos() polling this replaces.
        case QEvent::Enter:
        case QEvent::HoverMove:
        case QEvent::MouseMove:
        case QEvent::TabletMove:
            if (m_viewport && watched->isWidgetType() &&
                m_viewport->isAncestorOf(static_cast<QWidget *>(watched)))
                showActivity();
            break;
        default:
            break;
    }
    return QScrollBar::eventFilter(watched, event);
}

void OverlayScrollBar::setRangeVisible(bool visible) {
    m_rangeVisible = visible;
    setVisible(visible && maximum() > 0);
    updatePosition();
}

void OverlayScrollBar::setCompanion(OverlayScrollBar *companion) {
    if (m_companion == companion)
        return;
    m_companion = companion;
    updatePosition();
}

void OverlayScrollBar::setGeometryHost(QWidget *host) {
    if (m_geometryHost == host && parentWidget() == host)
        return;
    if (m_geometryHost)
        m_geometryHost->removeEventFilter(this);
    m_geometryHost = host;
    setParent(host);
    if (host) {
        host->installEventFilter(this);
        updatePosition();
    }
}

bool OverlayScrollBar::willShow() const {
    return m_rangeVisible && maximum() > 0;
}

void OverlayScrollBar::updatePosition() {
    // Lay out the companion bar first, then this one, so this bar reads the
    // companion's freshest visibility state.
    if (m_companion)
        m_companion->updateLayout();
    updateLayout();
}

void OverlayScrollBar::updateLayout() {
    if (!m_viewport || !parentWidget())
        return;

    const auto mapped = m_viewport == parentWidget()
                            ? QPoint(0, 0)
                            : m_viewport->mapTo(parentWidget(), QPoint(0, 0));
    const bool companionShown = m_companion && m_companion->willShow();
    // With a geometry host (popup container, padded panel) the bar pins to the host's
    // trailing wall, so an inset viewport does not drag the bar over its content; the
    // inset acts as the gutter the handle rests in. Without one the bar follows the
    // viewport's trailing edge as before.
    const bool horizontal = orientation() == Qt::Horizontal;
    const int trailing =
        m_geometryHost
            ? (horizontal ? parentWidget()->height() : parentWidget()->width())
            : (horizontal ? mapped.y() + m_viewport->height() : mapped.x() + m_viewport->width());
    if (horizontal) {
        const int width =
            companionShown ? m_viewport->width() - thickness : m_viewport->width();
        setGeometry(mapped.x(), trailing - thickness, width, thickness);
    } else {
        const int height =
            companionShown ? m_viewport->height() - thickness : m_viewport->height();
        setGeometry(trailing - thickness, mapped.y(), thickness, height);
    }
    raise();
}

OverlayScrollBar *OverlayScrollBar::install(QAbstractScrollArea *scrollArea,
                                            Qt::Orientation orientation) {
    auto *bar = new OverlayScrollBar(orientation, scrollArea);
    bar->attachTo(scrollArea);
    bar->updatePosition();
    return bar;
}

OverlayScrollBar *OverlayScrollBar::installOn(QWidget *viewport, Qt::Orientation orientation) {
    auto *bar = new OverlayScrollBar(orientation, viewport);
    bar->attachToViewport(viewport);
    bar->updatePosition();
    return bar;
}

void OverlayScrollBar::setViewport(QWidget *viewport) {
    if (m_viewport == viewport)
        return;
    if (m_viewport)
        m_viewport->removeEventFilter(this);
    m_viewport = viewport;
    if (!m_viewport) {
        if (m_applicationFilterInstalled) {
            QCoreApplication::instance()->removeEventFilter(this);
            m_applicationFilterInstalled = false;
        }
        return;
    }
    m_viewport->setMouseTracking(true);
    m_viewport->installEventFilter(this);
    // Application-level filter: see pointer events for every widget in the
    // viewport subtree regardless of which child consumes them. Events aimed
    // at other windows never pass through this filter, so the bar can only be
    // shown by pointers actually moving inside this viewport.
    if (!m_applicationFilterInstalled) {
        QCoreApplication::instance()->installEventFilter(this);
        m_applicationFilterInstalled = true;
    }
}
