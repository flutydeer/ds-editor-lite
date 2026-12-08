#include "EditorScrollBars.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "EditorScrollUtils.h"
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/SystemUtils.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOptionSlider>
#include <QTabletEvent>
#include <QTouchEvent>
#include <algorithm>

static void registerEditorScrollBars() {
    Q_INIT_RESOURCE(lite_res);
    qmlRegisterType<EditorScrollBar>("DsEditor.Canvas", 1, 0, "EditorScrollBarItem");
}
Q_COREAPP_STARTUP_FUNCTION(registerEditorScrollBars)

namespace {
    QStyle *widgetStyle() {
        return qobject_cast<QApplication *>(QCoreApplication::instance()) ? QApplication::style()
                                                                          : nullptr;
    }
}

EditorScrollBar::EditorScrollBar(QQuickItem *parent)
    : QQuickPaintedItem(parent), OverlayScrollBarVisual(this, [this] {
          setOpacity(m_persistent || handleVisibility() > 0 ? 1 : 0);
          update();
      }) {
    setImplicitSize(thickness, thickness);
    auto *theme = ThemeManager::instance();
    const auto updateInk = [this, theme] {
        const auto ink = theme->semanticColor(QStringLiteral("scrollbar.handleEmphasis"));
        setHandleColor(ink.isValid() ? ink : QColor(Qt::white));
    };
    connect(theme, &ThemeManager::themeChanged, this, updateInk);
    updateInk();
    setOpacity(0);
    connect(this, &EditorScrollBar::metricsChanged, this, &QQuickItem::update);
    setSmooth(false);
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setAcceptTouchEvents(true);
    setFocusPolicy(Qt::TabFocus);
    setZ(100);
    connect(&m_repeat, &QTimer::timeout, this, [this] {
        m_repeat.setInterval(50);
        repeatPage();
    });
    connect(this, &QQuickItem::visibleChanged, this, [this] {
        if (!isVisible()) {
            endInteraction();
            setHovered(false);
        }
    });
}

EditorScrollBar::~EditorScrollBar() {
    disconnect(this, nullptr, this, nullptr);
}

void EditorScrollBar::setPersistent(bool value) {
    if (value == m_persistent)
        return;
    m_persistent = value;
    setOpacity(m_persistent || handleVisibility() > 0 ? 1 : 0);
    emit metricsChanged();
}

void EditorScrollBar::setPixelOffset(QPointF offset) {
    if (m_pixelOffset != offset) {
        m_pixelOffset = offset;
        update();
    }
}

void EditorScrollBar::paint(QPainter *painter) {
    const auto dpr = window() ? qreal(float(window()->effectiveDevicePixelRatio())) : 1;
    const auto transform = painter->deviceTransform();
    if (transform.m11() > 0 && transform.m22() > 0)
        painter->scale(dpr / transform.m11(), dpr / transform.m22());
    painter->translate(m_pixelOffset);
    if (!m_persistent) {
        paintHandle(*painter, m_orientation, size().toSize(), 0, m_maximum, m_page, m_value);
        return;
    }
    if (m_maximum == 0)
        return;
    const auto rect = thumb();
    const bool pressed = m_interaction == Interaction::Drag;
    const bool hovered = m_pointerInside && m_pointer >= axisPosition(rect.topLeft()) &&
                         m_pointer <= axisPosition(rect.bottomRight());
    const auto radius = pressed || hovered ? 3 : 2;
    const auto inset = [radius](qreal extent) {
        // A short thumb still needs a visible center after its padding is applied.
        return std::clamp(extent / 2 - radius, qreal(0), qreal(thickness) / 2 - radius);
    };
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(pressed ? m_handlePressed : hovered ? m_handleHover : m_handleFill);
    const auto dx = inset(rect.width());
    const auto dy = inset(rect.height());
    painter->drawRoundedRect(rect.adjusted(dx, dy, -dx, -dy), radius, radius);
}

void EditorScrollBar::setMetrics(int maximum, int page, int singleStep, int value) {
    const bool rangeChanged = m_maximum != maximum;
    if (rangeChanged || m_page != page || m_step != singleStep) {
        m_maximum = maximum;
        m_page = page;
        m_step = singleStep;
        if (rangeChanged && maximum > 0 && m_revealOnRangeChange)
            showActivity();
        emit metricsChanged();
        update();
    }
    setValue(value);
}

void EditorScrollBar::setValue(int value) {
    value = std::clamp(value, 0, m_maximum);
    if (value == m_value)
        return;
    m_value = value;
    showActivity();
    update();
    emit valueChanged();
}

void EditorScrollBar::moveByPage(int direction) {
    setValue(int(std::clamp<qint64>(m_value + qint64(direction) * m_page, 0, m_maximum)));
}

void EditorScrollBar::moveByStep(int direction) {
    setValue(int(std::clamp<qint64>(m_value + qint64(direction) * m_step, 0, m_maximum)));
}

qreal EditorScrollBar::axisPosition(QPointF point) const {
    return m_orientation == Qt::Horizontal ? point.x() : point.y();
}

QRectF EditorScrollBar::thumb() const {
    if (m_persistent) {
        const int length = qRound(m_orientation == Qt::Horizontal ? width() : height());
        const auto minHandle =
            widgetStyle() ? widgetStyle()->pixelMetric(QStyle::PM_ScrollBarSliderMin) : 20;
        const auto total = std::max<qint64>(1, qint64(m_maximum) + m_page);
        const int handle =
            qBound(std::min(length, minHandle), int(qint64(length) * m_page / total), length);
        const int start = QStyle::sliderPositionFromValue(0, m_maximum, m_value, length - handle);
        return m_orientation == Qt::Horizontal ? QRectF(start, 0, handle, height())
                                               : QRectF(0, start, width(), handle);
    }
    return handleRect(m_orientation, size().toSize(), 0, m_maximum, m_page, m_value, 0);
}

int EditorScrollBar::valueAt(qreal leading) const {
    const auto handle = thumb();
    const int padding = m_persistent ? 0 : margin;
    const int travel =
        qRound(axisPosition({width() - handle.width(), height() - handle.height()})) - 2 * padding;
    return QStyle::sliderValueFromPosition(0, m_maximum, qRound(leading) - padding,
                                           std::max(0, travel));
}

void EditorScrollBar::scrollToPointer() {
    setValue(valueAt(m_menuPosition));
}

void EditorScrollBar::beginAt(QPointF point, Qt::MouseButton button,
                              Qt::KeyboardModifiers modifiers) {
    showActivity();
    m_pointer = axisPosition(point);
    const auto handle = thumb();
    const auto start = axisPosition(handle.topLeft());
    const auto end = axisPosition(handle.bottomRight());
    const bool hit = m_pointer >= start && m_pointer <= end;
    QStyleOptionSlider option;
    option.orientation = m_orientation;
    option.keyboardModifiers = modifiers;
    const auto hint = button == Qt::MiddleButton ? QStyle::SH_ScrollBar_MiddleClickAbsolutePosition
                                                 : QStyle::SH_ScrollBar_LeftClickAbsolutePosition;
    const auto *style = widgetStyle();
    const bool jump = style ? style->styleHint(hint, &option) : button == Qt::MiddleButton;
    if (button != Qt::LeftButton && !(button == Qt::MiddleButton && jump))
        return;
    emit interactionStarted();
    if (hit || jump) {
        m_interaction = Interaction::Drag;
        m_gripOffset = hit ? m_pointer - start : (end - start) / 2;
        setHandlePressed(true);
        if (!hit)
            setValue(valueAt(m_pointer - m_gripOffset));
    } else {
        m_interaction = Interaction::Page;
        m_pageDirection = m_pointer < start ? -1 : 1;
        repeatPage();
        m_repeat.start(500);
    }
    if (m_persistent)
        update();
}

void EditorScrollBar::repeatPage() {
    const auto handle = thumb();
    if ((m_pageDirection < 0 && m_pointer < axisPosition(handle.topLeft())) ||
        (m_pageDirection > 0 && m_pointer > axisPosition(handle.bottomRight())))
        moveByPage(m_pageDirection);
}

void EditorScrollBar::moveAt(QPointF point) {
    m_pointer = axisPosition(point);
    if (m_interaction == Interaction::Drag)
        setValue(valueAt(m_pointer - m_gripOffset));
}

void EditorScrollBar::endInteraction() {
    m_repeat.stop();
    m_interaction = Interaction::None;
    m_contextPressed = false;
    m_touchId = -1;
    setHandlePressed(false);
    if (m_persistent)
        update();
    setKeepMouseGrab(false);
    setKeepTouchGrab(false);
}

void EditorScrollBar::hoverEnterEvent(QHoverEvent *event) {
    m_pointerInside = true;
    m_pointer = axisPosition(event->position());
    update();
    showActivity();
    setHovered(true);
    event->accept();
}

void EditorScrollBar::hoverMoveEvent(QHoverEvent *event) {
    if (m_persistent) {
        m_pointer = axisPosition(event->position());
        update();
    }
    QQuickPaintedItem::hoverMoveEvent(event);
}

void EditorScrollBar::hoverLeaveEvent(QHoverEvent *event) {
    m_pointerInside = false;
    update();
    setHovered(false);
    event->accept();
}

void EditorScrollBar::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::RightButton)
        m_contextPressed = true;
    else
        beginAt(event->position(), event->button(), event->modifiers());
    setKeepMouseGrab(interacting());
    event->setAccepted(interacting());
}

void EditorScrollBar::mouseDoubleClickEvent(QMouseEvent *event) {
    mousePressEvent(event);
}

void EditorScrollBar::mouseMoveEvent(QMouseEvent *event) {
    setHovered(contains(event->position()));
    moveAt(event->position());
    event->accept();
}

void EditorScrollBar::mouseReleaseEvent(QMouseEvent *event) {
    if (m_persistent && m_contextPressed && event->button() == Qt::RightButton) {
        QContextMenuEvent context(QContextMenuEvent::Mouse, event->position().toPoint(),
                                  event->globalPosition().toPoint(), event->modifiers());
        openMenu(&context);
    }
    setHovered(contains(event->position()));
    endInteraction();
    event->accept();
}

void EditorScrollBar::mouseUngrabEvent() {
    endInteraction();
}

void EditorScrollBar::touchUngrabEvent() {
    endInteraction();
}

void EditorScrollBar::touchEvent(QTouchEvent *event) {
    if (event->type() == QEvent::TouchCancel) {
        endInteraction();
    } else if (m_touchId < 0 && event->type() == QEvent::TouchBegin && !event->points().isEmpty()) {
        const auto &point = event->points().first();
        m_touchId = point.id();
        beginAt(point.position(), Qt::LeftButton, {});
        setKeepTouchGrab(true);
    } else if (const auto *point = event->pointById(m_touchId)) {
        moveAt(point->position());
        if (point->state() == QEventPoint::Released)
            endInteraction();
    }
    event->accept();
}

void EditorScrollBar::wheelEvent(QWheelEvent *event) {
    event->ignore();
    const bool pixels = !m_wheelDevice.isDiscrete(event) && !event->pixelDelta().isNull();
    const QPoint delta = pixels ? event->pixelDelta() : event->angleDelta();
    if (delta.isNull())
        return;
    const QPoint alongAxis = m_orientation == Qt::Horizontal ? delta : delta.transposed();
    qreal change = -(alongAxis.x() ? alongAxis.x() : alongAxis.y());
    if (!pixels) {
        const bool pages = event->modifiers().testAnyFlags(Qt::ShiftModifier | Qt::ControlModifier);
        change = std::clamp(
            change / 120.0 *
                (pages ? m_page
                       : QGuiApplication::styleHints()->wheelScrollLines() * double(m_step)),
            -double(m_page), double(m_page));
    }
    if ((change < 0 && !m_value) || (change > 0 && m_value == m_maximum)) {
        m_wheelRemainder = 0;
        return;
    }
    if (change * m_wheelRemainder < 0)
        m_wheelRemainder = 0;
    change += m_wheelRemainder;
    const auto steps = qint64(change);
    m_wheelRemainder = change - steps;
    setValue(int(std::clamp<qint64>(qint64(m_value) + steps, 0, m_maximum)));
    event->accept();
}

void EditorScrollBar::keyPressEvent(QKeyEvent *event) {
    switch (event->key()) {
        case Qt::Key_Home:
            setValue(0);
            break;
        case Qt::Key_End:
            setValue(m_maximum);
            break;
        case Qt::Key_PageUp:
            moveByPage(-1);
            break;
        case Qt::Key_PageDown:
            moveByPage(1);
            break;
        case Qt::Key_Left:
            moveByStep(QGuiApplication::isRightToLeft() ? 1 : -1);
            break;
        case Qt::Key_Right:
            moveByStep(QGuiApplication::isRightToLeft() ? -1 : 1);
            break;
        case Qt::Key_Up:
            moveByStep(-1);
            break;
        case Qt::Key_Down:
            moveByStep(1);
            break;
        default:
            QQuickPaintedItem::keyPressEvent(event);
            return;
    }
    emit interactionStarted();
    event->accept();
}

bool EditorScrollBar::event(QEvent *event) {
    if (event->type() == QEvent::ContextMenu && openMenu(static_cast<QContextMenuEvent *>(event)))
        return true;
    return QQuickPaintedItem::event(event);
}

bool EditorScrollBar::openMenu(QContextMenuEvent *event) {
    if (const auto *style = widgetStyle();
        style && !style->styleHint(QStyle::SH_ScrollBar_ContextMenu))
        return false;
    const auto point = event->reason() == QContextMenuEvent::Keyboard
                           ? thumb().center()
                           : mapFromGlobal(event->globalPos());
    m_menuPosition = axisPosition(point);
    emit menuRequested(point);
    event->accept();
    return true;
}

bool EditorScrollBar::nativeMenuFrame() const {
#ifdef Q_OS_WIN
    return SystemUtils::isWindows11();
#else
    return false;
#endif
}

int EditorScrollBar::menuTextHeight(const QFont &font) const {
    return QFontMetrics(font).height();
}

void EditorScrollBar::styleMenuWindow(QQuickItem *content) const {
    auto *popup = content ? content->window() : nullptr;
    if (popup && popup != window() && nativeMenuFrame() &&
        QGuiApplication::platformName() == QStringLiteral("windows")) {
        const auto surface =
            ThemeManager::instance()->semanticColor(QStringLiteral("surface.popup"));
        popup->setColor(surface.alpha() == 255 ? surface : QColor(Qt::transparent));
        WindowFrameUtils::applyPopupEffects(*popup, WindowFrameUtils::CornerPreference::RoundSmall);
    }
}

EditorScrollBars::EditorScrollBars(QQuickItem &viewport)
    : QObject(&viewport), m_viewport(viewport) {
    auto *engine = qmlEngine(&viewport);
    if (!engine)
        engine = &sharedEditorQmlEngine();
    QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/ui/EditorScrollBar.qml")));
    const auto create = [&](Qt::Orientation orientation) {
        const auto properties = QVariantMap{
            {"orientation", QVariant::fromValue(orientation)},
            {"parent",      QVariant::fromValue(&viewport)  }
        };
        auto *bar =
            qobject_cast<EditorScrollBar *>(component.createWithInitialProperties(properties));
        if (!bar) {
            qWarning() << component.errors();
            bar = new EditorScrollBar(&viewport);
            bar->setProperty("orientation", QVariant::fromValue(orientation));
        }
        bar->setParent(this);
        bar->setVisible(false);
        const auto updateMenuColors = [bar] {
            auto *theme = ThemeManager::instance();
            if (bar->metaObject()->indexOfProperty("menuColors") >= 0) {
                QVariantMap palette;
                for (const auto key : {"surface.popup", "control.border.default", "text.primary",
                                       "control.fill.hover", "control.fill.disabled"})
                    palette.insert(QString::fromLatin1(key),
                                   theme->semanticColor(QString::fromLatin1(key)));
                bar->setProperty("menuColors", palette);
            }
        };
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, bar, updateMenuColors);
        updateMenuColors();
        connect(bar, &EditorScrollBar::valueChanged, this, [this] {
            if (!m_updating) {
                m_offset = {qreal(m_horizontal->value()), qreal(m_vertical->value())};
                emit offsetChangeRequested(m_offset);
            }
        });
        return bar;
    };
    m_horizontal = create(Qt::Horizontal);
    m_vertical = create(Qt::Vertical);
    const auto changeWindow = [this](QQuickWindow *window) {
        if (m_window)
            m_window->removeEventFilter(this);
        m_window = window;
        if (window)
            window->installEventFilter(this);
        updateGeometry();
    };
    connect(&viewport, &QQuickItem::windowChanged, this, changeWindow);
    connect(&viewport, &QQuickItem::xChanged, this, &EditorScrollBars::updateGeometry);
    connect(&viewport, &QQuickItem::yChanged, this, &EditorScrollBars::updateGeometry);
    const auto resized = [this] { setMetrics(m_content, m_offset, m_steps); };
    connect(&viewport, &QQuickItem::widthChanged, this, resized);
    connect(&viewport, &QQuickItem::heightChanged, this, resized);
    changeWindow(viewport.window());
}

void EditorScrollBars::setMetrics(const QSizeF &content, const QPointF &offset,
                                  const QSizeF &steps) {
    m_content = content;
    m_offset = offset;
    m_steps = steps;
    const auto configure = [](EditorScrollBar *bar, qreal contentLength, qreal viewportLength,
                              qreal offset, qreal step) {
        const int page = std::max(1, qRound(viewportLength));
        bar->setMetrics(EditorScrollUtils::rangeMaximum(contentLength, viewportLength), page,
                        std::max(1, qRound(step > 0 ? step : viewportLength / 10)),
                        EditorScrollUtils::boundedOffset(offset, contentLength, viewportLength));
    };
    m_updating = true;
    configure(m_horizontal, content.width(), m_viewport.width(), offset.x(), steps.width());
    configure(m_vertical, content.height(), m_viewport.height(), offset.y(), steps.height());
    m_updating = false;
    updateGeometry();
}

void EditorScrollBars::updateGeometry() {
    const auto dpr = m_window ? qreal(float(m_window->effectiveDevicePixelRatio())) : 1.0;
    const auto w = m_viewport.width();
    const auto h = m_viewport.height();
    const qreal strip = OverlayScrollBarVisual::thickness;
    const auto layout = [&](EditorScrollBar *bar, QPointF at, QSizeF size) {
        const QPointF scene = m_viewport.mapToScene(at) * dpr;
        const auto snap = QPointF(scene.toPoint()) - scene;
        bar->setPosition(at + snap / dpr);
        bar->setPixelOffset(-snap / dpr);
        bar->setSize(size.expandedTo(QSizeF(0, 0)));
        bar->setVisible(bar->maximum() > 0);
    };
    layout(m_horizontal, {0, h - strip}, {w - (m_vertical->maximum() ? strip : 0), strip});
    layout(m_vertical, {w - strip, 0}, {strip, h - (m_horizontal->maximum() ? strip : 0)});
}

EditorScrollBar *EditorScrollBars::barAt(QPointF point) const {
    for (auto *bar : {m_horizontal, m_vertical}) {
        if (bar->isVisible() && bar->contains(bar->mapFromItem(&m_viewport, point)))
            return bar;
    }
    return nullptr;
}

void EditorScrollBars::showActivity() {
    for (auto *bar : {m_horizontal, m_vertical})
        if (bar->isVisible())
            bar->showActivity();
}

bool EditorScrollBars::eventFilter(QObject *, QEvent *event) {
    if (!m_viewport.isVisible())
        return false;
    if (handleDirectEvent(event))
        return true;
    switch (event->type()) {
        case QEvent::WindowDeactivate:
        case QEvent::Hide:
            for (auto *bar : {m_horizontal, m_vertical}) {
                bar->endInteraction();
                bar->setHovered(false);
            }
            m_penBar.clear();
            break;
        case QEvent::MouseMove:
        case QEvent::HoverMove:
        case QEvent::TabletMove:
        case QEvent::TouchUpdate:
        case QEvent::Enter: {
            const auto *pointer = static_cast<QPointerEvent *>(event);
            if (!pointer->points().isEmpty() && m_viewport.contains(m_viewport.mapFromScene(
                                                    pointer->points().first().scenePosition())))
                showActivity();
            break;
        }
        case QEvent::DevicePixelRatioChange:
            updateGeometry();
            break;
        default:
            break;
    }
    return false;
}

bool EditorScrollBars::handleDirectEvent(QEvent *event) {
    if (event->type() == QEvent::ContextMenu) {
        auto *menu = static_cast<QContextMenuEvent *>(event);
        auto *bar = menu->reason() == QContextMenuEvent::Keyboard
                        ? (m_horizontal->hasActiveFocus()
                               ? m_horizontal
                               : (m_vertical->hasActiveFocus() ? m_vertical : nullptr))
                        : barAt(m_viewport.mapFromGlobal(menu->globalPos()));
        return bar && bar->openMenu(menu);
    }
    if (event->type() != QEvent::TabletPress && event->type() != QEvent::TabletMove &&
        event->type() != QEvent::TabletRelease)
        return false;
    auto *pen = static_cast<QTabletEvent *>(event);
    if (m_penBar && !m_penBar->isVisible())
        m_penBar.clear();
    if (!m_penBar) {
        if (event->type() != QEvent::TabletPress || pen->button() != Qt::LeftButton)
            return false;
        m_penBar = barAt(m_viewport.mapFromGlobal(pen->globalPosition()));
        if (!m_penBar)
            return false;
        m_penBar->beginAt(m_penBar->mapFromGlobal(pen->globalPosition()), Qt::LeftButton,
                          pen->modifiers());
    } else {
        m_penBar->moveAt(m_penBar->mapFromGlobal(pen->globalPosition()));
        if (!pen->buttons().testFlag(Qt::LeftButton) && pen->pressure() <= 0) {
            m_penBar->endInteraction();
            m_penBar.clear();
        }
    }
    pen->accept();
    return true;
}

bool EditorScrollBars::routesPointerEvent(QEvent *event) {
    // Route sequences that start on a scrollbar through Quick pointer delivery until release.
    const bool captured = m_horizontal->interacting() || m_vertical->interacting();
    switch (event->type()) {
        case QEvent::MouseMove: {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            showActivity();
            return captured || (!mouse->buttons() && barAt(mouse->position()));
        }
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
            return captured || barAt(static_cast<QMouseEvent *>(event)->position());
        case QEvent::MouseButtonRelease:
            return captured;
        case QEvent::Wheel:
            return barAt(static_cast<QWheelEvent *>(event)->position());
        case QEvent::TouchBegin: {
            const auto *touch = static_cast<QTouchEvent *>(event);
            return !touch->points().isEmpty() && barAt(touch->points().first().position());
        }
        case QEvent::TouchUpdate:
        case QEvent::TouchEnd:
        case QEvent::TouchCancel:
            return captured;
        case QEvent::TabletMove:
            showActivity();
            break;
        default:
            break;
    }
    return false;
}
