#include "PopupWindowStyle.h"
#include "ControlStyle.h"
#include "Bootstrap/D3D11Prewarm.h"

#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/SystemUtils.h>
#include <QGuiApplication>
#include <QPlatformSurfaceEvent>
#include <QScreen>
#include <private/qevent_p.h>
#include <private/qguiapplication_p.h>
#include <private/qpointingdevice_p.h>
#include <algorithm>

namespace {
    using Corners = WindowFrameUtils::CornerPreference;

    QRectF popupArea(QQuickItem &anchor) {
        const auto center = anchor.mapToGlobal(anchor.boundingRect().center());
        const auto *screen = QGuiApplication::screenAt(center.toPoint());
        if (!screen && anchor.window())
            screen = anchor.window()->screen();
        return screen ? QRectF(screen->availableGeometry()) : QRectF();
    }

    class PopupEffects final : public QObject {
    public:
        PopupEffects(Corners corners, QObject *parent) : QObject(parent), m_corners(corners) {
        }

        bool eventFilter(QObject *object, QEvent *event) override {
            if (event->type() == QEvent::PlatformSurface &&
                static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() ==
                    QPlatformSurfaceEvent::SurfaceCreated)
                WindowFrameUtils::applyPopupEffects(*static_cast<QWindow *>(object), m_corners);
            return false;
        }

    private:
        const Corners m_corners;
    };
}

PopupWindowStyle::PopupWindowStyle(QObject *parent)
    : QObject(parent), m_standardCorners(new PopupEffects(Corners::Round, this)),
      m_smallCorners(new PopupEffects(Corners::RoundSmall, this)) {
    qGuiApp->installEventFilter(this);
}

bool PopupWindowStyle::usesNativeFrame(const QColor &surface) {
    return surface.alpha() == 255 && QGuiApplication::platformName() == QStringLiteral("windows") &&
           SystemUtils::isWindows11();
}

bool PopupWindowStyle::consumeTouchMouse(QEvent *event) {
    if (event->type() != QEvent::MouseMove && event->type() != QEvent::MouseButtonPress &&
        event->type() != QEvent::MouseButtonDblClick && event->type() != QEvent::MouseButtonRelease)
        return false;
    // Windows promotes a finger to a mouse as well. Popup grabs run before
    // Quick discards this duplicate, so a press could close its own popup.
    const auto *mouse = static_cast<QMouseEvent *>(event);
    if (mouse->deviceType() != QInputDevice::DeviceType::TouchScreen ||
        mouse->button() == Qt::RightButton)
        return false;
    event->accept();
    return true;
}

bool PopupWindowStyle::eventFilter(QObject *watched, QEvent *event) {
    if (!watched->isWindowType())
        return false;
    const auto type = event->type();
    if (type == QEvent::TabletPress || type == QEvent::TabletMove || type == QEvent::TabletRelease) {
        // A popup can appear between pen down and pen up. Accepting a forwarded
        // tablet event skips Qt's button-state update and mouse synthesis.
        if (!qobject_cast<QQuickWindow *>(QGuiApplicationPrivate::activePopupWindow()))
            return false;
        event->ignore();
        return true;
    }

    auto *window = static_cast<QWindow *>(watched);
    if (window->type() != Qt::Popup && window->type() != Qt::ToolTip)
        return false;
    auto *quick = qobject_cast<QQuickWindow *>(window);
    if (!quick)
        return false;
    if (type == QEvent::Show) {
        D3D11Prewarm::preparePopup(*quick);
        WindowFrameUtils::deferPopupReveal(*quick);
    } else if (type == QEvent::Hide) {
        D3D11Prewarm::popupHidden(*quick);
    }
    if (window->type() != Qt::Popup)
        return false;
    if (consumeTouchMouse(event))
        return true;
    if (type == QEvent::TouchBegin) {
        const auto *touch = static_cast<QTouchEvent *>(event);
        if (touch->pointCount()) {
            const auto global = touch->points().constFirst().globalPosition().toPoint();
            // A cascading menu receives the parent's contact first. Decline
            // the forwarded press so Qt delivers the whole tap to its owner.
            for (auto *parent = window->transientParent(); parent && parent->type() == Qt::Popup;
                 parent = parent->transientParent()) {
                if (!window->geometry().contains(global) && parent->geometry().contains(global)) {
                    window->close();
                    event->ignore();
                    return true;
                }
            }
        }
    }
    if (type != QEvent::TouchCancel)
        return false;
    auto *cancel = static_cast<QTouchEvent *>(event);
    if (cancel->pointCount())
        return false;

    // Qt 6.11 popup windows inspect the first point before Quick's delivery agent
    // populates an empty cancellation. Keep the original event and its grabbers.
    if (const auto *device = cancel->pointingDevice()) {
        for (const auto &point : QPointingDevicePrivate::get(device)->activePoints.values())
            QMutableTouchEvent::addPoint(cancel, point.eventPoint);
    }
    return !cancel->pointCount();
}

void PopupWindowStyle::prepareSurface(QQuickWindow &window, const QColor &surface,
                                      Profile profile) {
    // Light parameter lists paint their rounded fill over a transparent window.
    const bool transparent =
        profile == ParameterSelector &&
        ThemeManager::instance()->colorType() == ThemeManager::ThemeColorType::Light;
    window.setColor(transparent ? QColor(Qt::transparent) : surface);
    const bool native = usesNativeFrame(surface);
    if (!window.handle()) {
        auto format = window.requestedFormat();
        if (native && !transparent)
            format.setAlphaBufferSize(0);
#ifdef Q_OS_WIN
        // A reopened popup needs a fresh frame even if its last present is still queued.
        if (window.rendererInterface()->graphicsApi() == QSGRendererInterface::Direct3D11 &&
            !qEnvironmentVariableIsSet("QT_D3D_MAX_FRAME_LATENCY"))
            format.setSwapInterval(0);
#endif
        window.setFormat(format);
    } else if (native) {
        WindowFrameUtils::applyPopupEffects(window, profile == ScrollMenu ? Corners::RoundSmall
                                                                          : Corners::Round);
    }
}

bool PopupWindowStyle::configureWindow(QQuickWindow *window, QQuickWindow *owner, QColor surface,
                                       QVariant initialPosition, Profile profile) {
    if (!window || !owner || window == owner || window->type() != Qt::Popup)
        return false;
    // A control can move between the main workspace and an overflow or detached window.
    if (!window->isVisible() && window->transientParent() != owner)
        window->setTransientParent(owner);
    if (!window->handle() && owner->flags().testFlag(Qt::WindowDoesNotAcceptFocus))
        window->setFlag(Qt::WindowDoesNotAcceptFocus);
    // Quick shows a Popup.Window before its positioner runs. Give the first native frame its anchor.
    if (!window->isVisible() && initialPosition.canConvert<QPointF>() &&
        !QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        const auto point = initialPosition.toPointF();
        window->setPosition(int(point.x()), int(point.y()));
    }
    auto *effects = profile == ScrollMenu ? m_smallCorners : m_standardCorners;
    if (!usesNativeFrame(surface)) {
        window->removeEventFilter(effects);
        window->setColor(Qt::transparent);
        return false;
    }
    prepareSurface(*window, surface, profile);
    window->installEventFilter(effects);
    return true;
}

qreal PopupWindowStyle::availableMenuHeight(QQuickItem *anchor) const {
    if (!anchor || !anchor->window())
        return 0;
    const auto bounds = popupArea(*anchor);
    const auto above = anchor->mapToGlobal(QPointF()).y() - bounds.top();
    const auto below = bounds.bottom() - anchor->mapToGlobal({0, anchor->height()}).y();
    return qFloor(std::clamp(std::max(above, below), qreal(0), bounds.height()));
}

QPointF PopupWindowStyle::below(QQuickItem *anchor, QSizeF size) const {
    if (!anchor || !anchor->window())
        return {};
    const auto top = anchor->mapToGlobal(QPointF());
    const auto bottom = anchor->mapToGlobal(QPointF(0, anchor->height()));
    const auto bounds = popupArea(*anchor);
    if (bounds.isEmpty() || !size.isValid())
        return {0, anchor->height()};
    const qreal below = bounds.bottom() - bottom.y();
    const qreal above = top.y() - bounds.top();
    const qreal y = below >= size.height() || below >= above ? bottom.y() : top.y() - size.height();
    const qreal x = top.x() + (QGuiApplication::isRightToLeft() ? anchor->width() - size.width() : 0);
    const qreal right = qMax(bounds.left(), bounds.right() - size.width());
    const qreal bottomLimit = qMax(bounds.top(), bounds.bottom() - size.height());
    return anchor->mapFromGlobal(QPointF(std::clamp(x, bounds.left(), right),
                                         std::clamp(y, bounds.top(), bottomLimit)));
}

ChoiceMetrics PopupWindowStyle::choiceMetrics(const QFont &font) {
    return {ControlStyle::listItemHeight(font, 0), 7};
}

QRectF PopupWindowStyle::placeChoice(QQuickItem *selector, int count,
                                      int padding, const ChoiceMetrics &metrics) const {
    if (!selector)
        return {};
    const auto field = selector->mapToGlobal(QPointF()).toPoint();
    const auto center = selector->mapToGlobal(selector->boundingRect().center()).toPoint();
    const auto *display = QGuiApplication::screenAt(center);
    if (!display) {
        display = selector->window() ? selector->window()->screen() : QGuiApplication::primaryScreen();
    }
    if (!display || display->availableGeometry().isEmpty())
        return {};
    const auto screen = display->availableGeometry();
    const int width = std::min(qRound(selector->width()), screen.width());
    const int row = metrics.rowHeight;
    int height = std::min(count * row + 2 * padding, screen.height());
    const auto fieldHeight = qRound(selector->height());
    int top = field.y();
    const int below = std::max(0, screen.bottom() + 1 - (field.y() + fieldHeight - 1));
    const int above = std::max(0, field.y() + 1 - screen.top());
    if (height <= below || (above < height && below >= above)) {
        height = std::min(height, below);
        top += fieldHeight - 1;
    } else {
        height = std::min(height, above);
        top += 1 - height;
    }
    const int left = std::clamp(field.x(), screen.left(), screen.right() - width + 1);
    top = std::clamp(top, screen.top(), screen.bottom() - height + 1);
    const auto offset = QPointF(left, top) - selector->mapToGlobal(QPointF());
    return QRectF(offset, QSizeF(width, height));
}

int PopupWindowStyle::menuPadding(const QColor &surface) {
    return usesNativeFrame(surface) ? 6 : 7;
}
