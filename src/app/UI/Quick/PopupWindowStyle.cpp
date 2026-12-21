#include "PopupWindowStyle.h"
#include "ControlStyle.h"

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QScopedValueRollback>
#include <QTouchEvent>
#include <QWheelEvent>
#include <algorithm>

namespace {
    constexpr qreal kWindowInset = 8;
    constexpr int kCloseOnPressOutside = 0x01;
    constexpr int kCloseOnPressOutsideParent = 0x02;

    QRectF clampBounds(const QQuickWindow *window) {
        if (!window)
            return {};
        return QRectF(0, 0, window->width(), window->height())
            .adjusted(kWindowInset, kWindowInset, -kWindowInset, -kWindowInset);
    }

    QQuickItem *popupContentItem(const QObject *popup) {
        return popup ? popup->property("contentItem").value<QQuickItem *>() : nullptr;
    }

    QQuickWindow *popupWindow(const QObject *popup) {
        auto *content = popupContentItem(popup);
        return content ? content->window() : nullptr;
    }

    bool popupIsOpen(const QObject *popup) {
        return popup && popup->property("visible").toBool();
    }

    bool containsGlobal(QQuickItem *item, const QPointF &globalPosition) {
        return item && item->window() && item->isVisible() &&
               item->contains(item->mapFromGlobal(globalPosition));
    }

    // Transparent layer between the window content and Popup.Item instances.
    // The overlay gives popup items a higher stacking order, so this item
    // absorbs hover, wheel and press events that miss every open popup.
    class PopupShieldItem final : public QQuickItem {
    public:
        explicit PopupShieldItem(QQuickItem *parent = nullptr) : QQuickItem(parent) {
            setAcceptedMouseButtons(Qt::AllButtons);
            setAcceptHoverEvents(true);
            setAcceptTouchEvents(true);
            setZ(-1);
        }

    protected:
        void mousePressEvent(QMouseEvent *event) override {
            event->accept();
        }
        void mouseMoveEvent(QMouseEvent *event) override {
            event->accept();
        }
        void mouseReleaseEvent(QMouseEvent *event) override {
            event->accept();
        }
        void mouseDoubleClickEvent(QMouseEvent *event) override {
            event->accept();
        }
        void wheelEvent(QWheelEvent *event) override {
            event->accept();
        }
        void touchEvent(QTouchEvent *event) override {
            event->accept();
        }
        void hoverEnterEvent(QHoverEvent *event) override {
            event->accept();
        }
        void hoverMoveEvent(QHoverEvent *event) override {
            event->accept();
        }
        void hoverLeaveEvent(QHoverEvent *event) override {
            event->accept();
        }
        bool event(QEvent *event) override {
            if (event->type() == QEvent::ContextMenu) {
                event->accept();
                return true;
            }
            return QQuickItem::event(event);
        }
    };

    class PopupRegistry final : public QObject {
    public:
        PopupRegistry() : QObject(qApp) {
            if (qApp)
                qApp->installEventFilter(this);
            ToolTip::setPopupOpenQuery([this] { return hasAnyOpenPopup(); });
        }

        void watch(QObject *popup) {
            if (!popup)
                return;
            ToolTip::dismissAll();
            const auto existing = std::find_if(m_popups.cbegin(), m_popups.cend(),
                                               [popup](const QPointer<QObject> &entry) {
                                                   return entry.data() == popup;
                                               });
            if (existing == m_popups.cend()) {
                m_popups.append(popup);
                connect(popup, &QObject::destroyed, this,
                        [this](QObject *object) { forget(object); });
            } else {
                m_popups.removeOne(*existing);
                m_popups.append(popup);
            }
            scheduleSync();
        }

        void unwatch(QObject *popup) {
            forget(popup);
        }

        [[nodiscard]] bool hasOpenPopup(const QWindow *window) const {
            if (!window)
                return false;
            for (const auto &entry : m_popups) {
                if (popupIsOpen(entry.data()) && popupWindow(entry.data()) == window)
                    return true;
            }
            return false;
        }

        [[nodiscard]] bool hasAnyOpenPopup() const {
            return std::any_of(m_popups.cbegin(), m_popups.cend(),
                               [](const QPointer<QObject> &entry) {
                                   return popupIsOpen(entry.data());
                               });
        }

    protected:
        bool eventFilter(QObject *watched, QEvent *event) override {
            const auto type = event->type();
            if (m_syncPending && isPointerEventType(type))
                syncShields();
            if (type == QEvent::ContextMenu) {
                auto *window = windowFor(watched);
                if (window && m_suppressContextMenuWindow == window) {
                    m_suppressContextMenuWindow.clear();
                    event->accept();
                    return true;
                }
                return false;
            }
            if (m_suppressContextMenuWindow &&
                (type == QEvent::KeyPress || type == QEvent::Wheel ||
                 type == QEvent::TouchBegin || type == QEvent::FocusOut ||
                 type == QEvent::WindowDeactivate || type == QEvent::Hide)) {
                m_suppressContextMenuWindow.clear();
            }
            if (type == QEvent::ShortcutOverride) {
                auto *window = windowFor(watched);
                if (window && hasOpenPopup(window)) {
                    event->accept();
                    return true;
                }
                return false;
            }
            if (type == QEvent::ApplicationDeactivate) {
                closeAll();
                return false;
            }
            if (type == QEvent::WindowDeactivate || type == QEvent::Hide) {
                if (auto *window = qobject_cast<QWindow *>(watched);
                    window && hasOpenPopup(window))
                    closeAll(window);
                return false;
            }
            if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) {
                auto *window = qobject_cast<QWindow *>(watched);
                auto *mouse = static_cast<QMouseEvent *>(event);
                if (mouse->source() == Qt::MouseEventSynthesizedBySystem)
                    return false;
                if (!window || !hasOpenPopup(window))
                    return false;
                if (m_swallowMouse) {
                    if (m_swallowWindow == window && mouse->device() == m_swallowDevice) {
                        event->accept();
                        return true;
                    }
                    clearGesture();
                }
                const auto open = openPopups(window);
                if (open.isEmpty())
                    return false;
                auto *topContent = popupContentItem(open.last());
                if (!topContent || !topContent->window())
                    return false;
                const auto position = mouse->globalPosition();
                if (containsGlobal(topContent, position))
                    return false;
                const bool rightButton = mouse->button() == Qt::RightButton;
                if (!rightButton) {
                    bool insideOlderPopup = false;
                    for (int i = 0; i + 1 < open.size(); ++i) {
                        if (containsGlobal(popupContentItem(open.at(i)), position)) {
                            insideOlderPopup = true;
                            break;
                        }
                    }
                    if (!insideOlderPopup)
                        return false;
                }
                closeEligiblePopups(window, position);
                m_swallowMouse = true;
                m_swallowWindow = window;
                m_swallowButton = mouse->button();
                m_swallowDevice = mouse->device();
                if (rightButton)
                    m_suppressContextMenuWindow = window;
                event->accept();
                return true;
            }
            if (type == QEvent::MouseButtonRelease || type == QEvent::MouseMove) {
                auto *mouse = static_cast<QMouseEvent *>(event);
                if (m_swallowMouse && m_swallowWindow == windowFor(watched) &&
                    mouse->device() == m_swallowDevice) {
                    if (type == QEvent::MouseButtonRelease &&
                        mouse->button() == m_swallowButton) {
                        clearGesture();
                    }
                    event->accept();
                    return true;
                }
                return false;
            }
            return false;
        }

    private:
        struct WindowShield {
            QPointer<QQuickWindow> window;
            QPointer<QQuickItem> overlay;
            QPointer<PopupShieldItem> shield;
        };

        static bool isPointerEventType(const QEvent::Type type) {
            switch (type) {
                case QEvent::MouseButtonPress:
                case QEvent::MouseButtonRelease:
                case QEvent::MouseButtonDblClick:
                case QEvent::MouseMove:
                case QEvent::HoverEnter:
                case QEvent::HoverMove:
                case QEvent::HoverLeave:
                case QEvent::Wheel:
                case QEvent::TouchBegin:
                case QEvent::TouchUpdate:
                case QEvent::TouchEnd:
                case QEvent::TouchCancel:
                case QEvent::TabletPress:
                case QEvent::TabletMove:
                case QEvent::TabletRelease:
                case QEvent::ContextMenu:
                    return true;
                default:
                    return false;
            }
        }

        static QWindow *windowFor(const QObject *watched) {
            if (auto *window = qobject_cast<const QWindow *>(watched))
                return const_cast<QWindow *>(window);
            if (auto *item = qobject_cast<const QQuickItem *>(watched))
                return item->window();
            return nullptr;
        }

        void forget(QObject *popup) {
            bool changed = false;
            for (int i = m_popups.size() - 1; i >= 0; --i) {
                if (!m_popups.at(i) || m_popups.at(i).data() == popup) {
                    m_popups.removeAt(i);
                    changed = true;
                }
            }
            if (changed)
                scheduleSync();
        }

        void scheduleSync() {
            if (m_syncPending)
                return;
            m_syncPending = true;
            QMetaObject::invokeMethod(
                this,
                [this] {
                    m_syncPending = false;
                    syncShields();
                },
                Qt::QueuedConnection);
        }

        void clearGesture() {
            m_swallowMouse = false;
            m_swallowWindow.clear();
            m_swallowButton = Qt::NoButton;
            m_swallowDevice = nullptr;
        }

        [[nodiscard]] QList<QObject *> openPopups(const QWindow *window) const {
            QList<QObject *> popups;
            for (const auto &entry : m_popups) {
                if (popupIsOpen(entry.data()) && popupWindow(entry.data()) == window)
                    popups.append(entry.data());
            }
            return popups;
        }

        void closePopups(const QList<QPointer<QObject>> &popups) {
            for (auto it = popups.crbegin(); it != popups.crend(); ++it) {
                auto *popup = it->data();
                if (popupIsOpen(popup))
                    QMetaObject::invokeMethod(popup, "close");
            }
        }

        void closeEligiblePopups(QWindow *window, const QPointF &globalPosition) {
            const auto open = openPopups(window);
            QList<QPointer<QObject>> closing;
            for (auto it = open.crbegin(); it != open.crend(); ++it) {
                auto *popup = *it;
                const int policy = popup->property("closePolicy").toInt();
                bool closes = false;
                if ((policy & kCloseOnPressOutside) &&
                    !containsGlobal(popupContentItem(popup), globalPosition)) {
                    closes = true;
                }
                if (!closes && (policy & kCloseOnPressOutsideParent)) {
                    if (auto *parent = popup->property("parent").value<QQuickItem *>();
                        parent && !containsGlobal(parent, globalPosition)) {
                        closes = true;
                    }
                }
                if (closes)
                    closing.append(popup);
            }
            closePopups(closing);
        }

        void closeAll(const QWindow *onlyWindow = nullptr) {
            QList<QPointer<QObject>> closing;
            for (const auto &entry : m_popups) {
                if (!popupIsOpen(entry.data()))
                    continue;
                if (onlyWindow && popupWindow(entry.data()) != onlyWindow)
                    continue;
                closing.append(entry);
            }
            closePopups(closing);
        }

        void syncShields() {
            if (m_syncing)
                return;
            const QScopedValueRollback guard(m_syncing, true);
            QList<QQuickWindow *> needed;
            for (const auto &entry : m_popups) {
                if (!popupIsOpen(entry.data()))
                    continue;
                auto *window = popupWindow(entry.data());
                if (window && !needed.contains(window))
                    needed.append(window);
            }
            for (int i = m_shields.size() - 1; i >= 0; --i) {
                auto &info = m_shields[i];
                if (!info.window || !info.shield) {
                    m_shields.removeAt(i);
                    continue;
                }
                if (needed.contains(info.window.data()))
                    attachShield(info);
                else
                    detachShield(info);
            }
            for (auto *window : needed) {
                const bool exists = std::any_of(
                    m_shields.cbegin(), m_shields.cend(),
                    [window](const WindowShield &info) { return info.window == window; });
                if (exists)
                    continue;
                WindowShield info;
                info.window = window;
                info.shield = new PopupShieldItem();
                info.shield->setParent(window);
                m_shields.append(info);
                attachShield(m_shields.last());
            }
        }

        void attachShield(WindowShield &info) {
            if (!info.window || !info.shield || info.shield->parentItem())
                return;
            if (!info.overlay) {
                auto *overlayObject =
                    info.window->property("_q_QQuickOverlay").value<QObject *>();
                info.overlay = qobject_cast<QQuickItem *>(overlayObject);
                if (!info.overlay)
                    return;
                connect(info.overlay, &QQuickItem::widthChanged, info.shield,
                        [shield = QPointer<QQuickItem>(info.shield),
                         overlay = QPointer<QQuickItem>(info.overlay)] {
                            if (shield && overlay)
                                shield->setWidth(overlay->width());
                        });
                connect(info.overlay, &QQuickItem::heightChanged, info.shield,
                        [shield = QPointer<QQuickItem>(info.shield),
                         overlay = QPointer<QQuickItem>(info.overlay)] {
                            if (shield && overlay)
                                shield->setHeight(overlay->height());
                        });
            }
            info.shield->setSize(QSizeF(info.overlay->width(), info.overlay->height()));
            info.shield->setZ(-1);
            info.shield->setParentItem(info.overlay);
            info.shield->setVisible(true);
        }

        static void detachShield(WindowShield &info) {
            if (!info.shield || !info.shield->parentItem())
                return;
            info.shield->setParentItem(nullptr);
            info.shield->setVisible(false);
        }

        QList<QPointer<QObject>> m_popups;
        QList<WindowShield> m_shields;
        bool m_syncPending = false;
        bool m_syncing = false;
        bool m_swallowMouse = false;
        QPointer<QWindow> m_swallowWindow;
        QPointer<QWindow> m_suppressContextMenuWindow;
        Qt::MouseButton m_swallowButton = Qt::NoButton;
        const QInputDevice *m_swallowDevice = nullptr;
    };

    PopupRegistry &popupRegistry() {
        static auto *registry = new PopupRegistry;
        return *registry;
    }
}

PopupWindowStyle::PopupWindowStyle(QObject *parent) : QObject(parent) {
    connect(ThemeManager::instance(), &ThemeManager::animationSettingsChanged, this,
            &PopupWindowStyle::motionScaleChanged);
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

QPointF PopupWindowStyle::below(QQuickItem *anchor, QSizeF size) const {
    if (!anchor || !anchor->window() || !size.isValid())
        return {};
    auto *window = anchor->window();
    const auto bounds = clampBounds(window);
    const auto topLeft = anchor->mapToScene(QPointF());
    const auto bottom = anchor->mapToScene(QPointF(0, anchor->height()));
    const qreal below = bounds.bottom() - bottom.y();
    const qreal above = topLeft.y() - bounds.top();
    const qreal y =
        below >= size.height() || below >= above ? bottom.y() : topLeft.y() - size.height();
    const qreal x =
        topLeft.x() + (QGuiApplication::isRightToLeft() ? anchor->width() - size.width() : 0);
    const auto clampedX =
        std::clamp(x, bounds.left(), std::max(bounds.left(), bounds.right() - size.width()));
    const auto clampedY =
        std::clamp(y, bounds.top(), std::max(bounds.top(), bounds.bottom() - size.height()));
    return anchor->mapFromScene(QPointF(clampedX, clampedY));
}

ChoiceMetrics PopupWindowStyle::choiceMetrics(const QFont &font) {
    return {ControlStyle::listItemHeight(font, 0), 7};
}

QRectF PopupWindowStyle::placeChoice(QQuickItem *selector, int count, int padding,
                                     const ChoiceMetrics &metrics) const {
    if (!selector || !selector->window())
        return {};
    const auto bounds = clampBounds(selector->window());
    const auto field = selector->mapToScene(QPointF());
    const int width = std::min(qRound(selector->width()), qRound(bounds.width()));
    const int row = metrics.rowHeight;
    int height = std::min(count * row + 2 * padding, qRound(bounds.height()));
    const auto fieldHeight = qRound(selector->height());
    int top = qRound(field.y());
    const int below = std::max(0, qRound(bounds.bottom() + 1 - (field.y() + fieldHeight - 1)));
    const int above = std::max(0, qRound(field.y() + 1 - bounds.top()));
    if (height <= below || (above < height && below >= above)) {
        height = std::min(height, below);
        top += fieldHeight - 1;
    } else {
        height = std::min(height, above);
        top += 1 - height;
    }
    const int left =
        std::clamp(qRound(field.x()), qRound(bounds.left()), qRound(bounds.right()) - width + 1);
    top = std::clamp(top, qRound(bounds.top()), qRound(bounds.bottom()) - height + 1);
    const auto offset = QPointF(left, top) - field;
    return QRectF(offset, QSizeF(width, height));
}

int PopupWindowStyle::menuPadding(const QColor &) {
    return 7;
}

QColor PopupWindowStyle::popupSurface(const QColor &surface, bool) {
    auto color = surface;
    color.setAlpha(0xD9);
    return color;
}

QQuickItem *PopupWindowStyle::workspaceBackdrop(QQuickItem *item) {
    if (!item || !item->window() || !item->window()->contentItem())
        return nullptr;
    auto *backdrop =
        item->window()->contentItem()->findChild<QQuickItem *>(QStringLiteral("workspaceBackdrop"));
    return backdrop && !backdrop->isAncestorOf(item) ? backdrop : nullptr;
}

bool PopupWindowStyle::blurAvailable(QQuickItem *item) {
    if (!item || !item->window())
        return false;
    const auto *renderer = item->window()->rendererInterface();
    if (!renderer)
        return false;
    const auto api = renderer->graphicsApi();
    return api != QSGRendererInterface::Software && api != QSGRendererInterface::OpenVG;
}

void PopupWindowStyle::watchPopup(QObject *popup) {
    popupRegistry().watch(popup);
}

void PopupWindowStyle::unwatchPopup(QObject *popup) {
    popupRegistry().unwatch(popup);
}

bool PopupWindowStyle::hasOpenPopup(const QWindow *window) {
    return popupRegistry().hasOpenPopup(window);
}

qreal PopupWindowStyle::motionScale() const {
    return ThemeManager::instance()->animationScale();
}
