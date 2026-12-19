#include "PopupWindowStyle.h"
#include "ControlStyle.h"
#include "QuickGraphicsSharing.h"

#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/SystemUtils.h>
#include <QEventLoop>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QScreen>
#include <QSet>
#include <QTimer>
#include <private/qevent_p.h>
#include <private/qguiapplication_p.h>
#include <private/qpointingdevice_p.h>
#include <algorithm>

namespace {
    using Corners = WindowFrameUtils::CornerPreference;
    Q_LOGGING_CATEGORY(lcPopupWarmup, "dseditor.quick.popup");
    int warmingPopups = 0;
    bool refreshScheduled = false;

    struct WarmedPopup {
        QPointer<QObject> popup;
        QPointer<QQuickItem> anchor;
    };

    QList<WarmedPopup> &warmedPopupRegistry() {
        static auto *entries = new QList<WarmedPopup>;
        return *entries;
    }

    void rememberWarmedPopup(QObject *popup, QQuickItem *anchor) {
        auto &entries = warmedPopupRegistry();
        entries.removeIf([](const WarmedPopup &entry) { return entry.popup.isNull(); });
        for (auto &entry : entries) {
            if (entry.popup == popup) {
                entry.anchor = anchor;
                return;
            }
        }
        entries.append({popup, anchor});
    }

    void refreshWarmedPopups() {
        const auto entries = warmedPopupRegistry();
        for (const auto &entry : entries) {
            auto *popup = entry.popup.data();
            // Visible popups update in place and never enter the refresh below.
            if (!popup || popup->property("visible").toBool())
                continue;
            if (popup->property("prewarmed").isValid())
                popup->setProperty("prewarmed", false);
        }
        int refreshed = 0;
        for (auto index = entries.size(); index-- > 0;) {
            const auto &entry = entries.at(index);
            auto *popup = entry.popup.data();
            if (!popup || popup->property("visible").toBool())
                continue;
            // A parent menu refreshes its submenus while it is still open.
            if (popup->property("prewarmed").toBool())
                continue;
            if (PopupWindowStyle::warmUpPopup(popup, entry.anchor.data()))
                ++refreshed;
        }
        qCDebug(lcPopupWarmup) << "refreshed warmed popups after theme change" << refreshed;
    }

    void ensureWarmedPopupThemeRefresh() {
        static bool connected = false;
        if (connected)
            return;
        connected = true;
        QObject::connect(ThemeManager::instance(), &ThemeManager::themeChanged,
                         QCoreApplication::instance(), [] {
                             if (refreshScheduled)
                                 return;
                             refreshScheduled = true;
                             QTimer::singleShot(0, QCoreApplication::instance(), [] {
                                 refreshScheduled = false;
                                 refreshWarmedPopups();
                             });
                         });
    }

    void collectWarmable(QObject *object, QSet<QObject *> &visited, QList<QObject *> &found) {
        if (!object || visited.contains(object))
            return;
        visited.insert(object);
        if (object->metaObject()->indexOfMethod("prewarmPopups()") >= 0)
            found.append(object);
        for (auto *child : object->children())
            collectWarmable(child, visited, found);
        if (auto *item = qobject_cast<QQuickItem *>(object)) {
            for (auto *child : item->childItems())
                collectWarmable(child, visited, found);
        }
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

bool PopupWindowStyle::adoptGraphics(QQuickWindow *window, QQuickWindow *owner) {
    if (!window)
        return false;
    QuickGraphicsSharing::adopt(*window, owner);
    return true;
}

bool PopupWindowStyle::warmUpPopup(QObject *popup, QQuickItem *anchor) {
    if (!popup)
        return false;
    const bool opensBelow = popup->metaObject()->indexOfMethod("openBelow(QQuickItem*)") >= 0;
    if (opensBelow && !anchor)
        return false;
    const bool hasPrewarming = popup->property("prewarming").isValid();
    if (hasPrewarming)
        popup->setProperty("prewarming", true);
    ++warmingPopups;
    bool rendered = false;
    QEventLoop frameLoop;
    const bool opened =
        opensBelow ? QMetaObject::invokeMethod(popup, "openBelow", Q_ARG(QQuickItem *, anchor))
                   : QMetaObject::invokeMethod(popup, "open");
    auto *content = popup->property("contentItem").value<QQuickItem *>();
    auto *window = content ? content->window() : nullptr;
    if (opened && window) {
        connect(window, &QQuickWindow::frameSwapped, &frameLoop, [&] {
            rendered = true;
            frameLoop.quit();
        });
        connect(window, &QQuickWindow::sceneGraphError, &frameLoop,
                [&] { frameLoop.quit(); });
        QTimer::singleShot(3000, &frameLoop, &QEventLoop::quit);
        frameLoop.exec();
    }
    if (rendered && popup->metaObject()->indexOfMethod("warmUpChildren()") >= 0)
        QMetaObject::invokeMethod(popup, "warmUpChildren");
    QMetaObject::invokeMethod(popup, "close");
    --warmingPopups;
    if (hasPrewarming)
        popup->setProperty("prewarming", false);
    if (window)
        window->setOpacity(1.0);
    if (rendered) {
        ensureWarmedPopupThemeRefresh();
        rememberWarmedPopup(popup, anchor);
        if (popup->property("prewarmed").isValid())
            popup->setProperty("prewarmed", true);
    }
    qCDebug(lcPopupWarmup) << (rendered ? "warmed popup" : "popup warm-up timed out")
                           << popup->metaObject()->className() << popup->objectName()
                           << "opened" << opened;
    return rendered;
}

bool PopupWindowStyle::isWarmingUp() {
    return warmingPopups > 0;
}

int PopupWindowStyle::warmUpWindow(QQuickWindow *window) {
    if (!window || !window->contentItem())
        return 0;
    QSet<QObject *> visited;
    QList<QObject *> objects;
    collectWarmable(window->contentItem(), visited, objects);
    int warmed = 0;
    for (auto *object : objects) {
        if (object->metaObject()->indexOfMethod("prewarmPopups()") < 0)
            continue;
        if (QMetaObject::invokeMethod(object, "prewarmPopups"))
            ++warmed;
    }
    qCDebug(lcPopupWarmup) << "window popup warm-up components" << warmed;
    return warmed;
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
    if (window->type() != Qt::Popup || !qobject_cast<QQuickWindow *>(window))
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
    if (!usesNativeFrame(surface))
        return;
    if (window.handle()) {
        WindowFrameUtils::applyPopupEffects(window, profile == ScrollMenu ? Corners::RoundSmall
                                                                          : Corners::Round);
    } else if (!transparent) {
        auto format = window.format();
        format.setAlphaBufferSize(0);
        window.setFormat(format);
    }
}

bool PopupWindowStyle::configureWindow(QQuickWindow *window, QQuickWindow *owner, QColor surface,
                                       QVariant initialPosition, Profile profile) {
    if (!window || !owner || window == owner || window->type() != Qt::Popup)
        return false;
    QuickGraphicsSharing::adopt(*window, owner);
    auto *effects = profile == ScrollMenu ? m_smallCorners : m_standardCorners;
    if (warmingPopups > 0) {
        window->removeEventFilter(effects);
        window->setColor(Qt::transparent);
        window->setOpacity(0.0);
        return false;
    }
    window->setOpacity(1.0);
    if (!window->handle() && owner->flags().testFlag(Qt::WindowDoesNotAcceptFocus))
        window->setFlag(Qt::WindowDoesNotAcceptFocus);
    // Quick shows a Popup.Window before its positioner runs. Give the first native frame its anchor.
    if (!window->isVisible() && initialPosition.canConvert<QPointF>() &&
        !QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        const auto point = initialPosition.toPointF();
        window->setPosition(int(point.x()), int(point.y()));
    }
    if (!usesNativeFrame(surface)) {
        window->removeEventFilter(effects);
        window->setColor(Qt::transparent);
        return false;
    }
    prepareSurface(*window, surface, profile);
    window->installEventFilter(effects);
    return true;
}

QPointF PopupWindowStyle::below(QQuickItem *anchor, QSizeF size) const {
    if (!anchor || !anchor->window())
        return {};
    const auto top = anchor->mapToGlobal(QPointF());
    const auto bottom = anchor->mapToGlobal(QPointF(0, anchor->height()));
    const auto center = anchor->mapToGlobal(anchor->boundingRect().center());
    const auto *screen = QGuiApplication::screenAt(center.toPoint());
    if (!screen)
        screen = anchor->window()->screen();
    if (!screen || !size.isValid())
        return {0, anchor->height()};
    const auto bounds = QRectF(screen->availableGeometry());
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
