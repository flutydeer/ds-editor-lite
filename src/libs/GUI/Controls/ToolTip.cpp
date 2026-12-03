#include "ToolTip.h"
#include "ToolTipItem.h"

#include <QApplication>
#include <QAccessibleObject>
#include <QHideEvent>
#include <QPropertyAnimation>
#include <QQuickRenderControl>
#include <QQuickWidget>
#include <QScreen>
#include <QStyle>
#include <QTextDocument>
#include <QWidget>

#include <algorithm>

namespace {
#if QT_CONFIG(accessibility)
    QString plainText(const QString &text) {
        if (!Qt::mightBeRichText(text))
            return text;
        QTextDocument document;
        document.setHtml(text);
        return document.toPlainText();
    }

    class AccessibleToolTip final : public QAccessibleObject {
    public:
        explicit AccessibleToolTip(ToolTip *tip) : QAccessibleObject(tip) {
        }

        QAccessibleInterface *parent() const override {
            auto *tip = window();
            if (!tip)
                return nullptr;
            if (auto *owner = tip->transientParent())
                return QAccessible::queryAccessibleInterface(owner);
            return QAccessible::queryAccessibleInterface(qGuiApp);
        }

        ToolTip *window() const override {
            return qobject_cast<ToolTip *>(object());
        }

        QAccessibleInterface *child(int) const override {
            return nullptr;
        }

        int childCount() const override {
            return 0;
        }

        int indexOfChild(const QAccessibleInterface *) const override {
            return -1;
        }

        QAccessible::Role role() const override {
            return QAccessible::ToolTip;
        }

        QRect rect() const override {
            const auto *tip = window();
            return tip ? tip->visibleCardGeometry() : QRect();
        }

        QAccessible::State state() const override {
            QAccessible::State result;
            const auto *tip = window();
            result.invalid = !tip;
            result.invisible = !tip || !tip->isVisible();
            result.readOnly = true;
            return result;
        }

        QString text(QAccessible::Text kind) const override {
            const auto *tip = window();
            if (!tip)
                return {};
            if (kind == QAccessible::Name)
                return plainText(tip->title());
            if (kind == QAccessible::Accelerator)
                return tip->shortcutKey();
            if (kind == QAccessible::Description) {
                auto lines = tip->message();
                for (auto &line : lines)
                    line = plainText(line);
                return lines.join(QLatin1Char('\n'));
            }
            return {};
        }
    };

    QAccessibleInterface *accessibleTip(const QString &className, QObject *object) {
        return className == QLatin1String("ToolTip")
                   ? new AccessibleToolTip(static_cast<ToolTip *>(object))
                   : nullptr;
    }

    void notifyAccessible(ToolTip *tip, QAccessible::Event type) {
        if (tip->isVisible() && QAccessible::isActive()) {
            QAccessibleEvent event(tip, type);
            QAccessible::updateAccessibility(&event);
        }
    }
#endif

    QWindow *ownerWindow(QObject *owner) {
        for (auto *object = owner; object; object = object->parent()) {
            if (auto *quick = qobject_cast<QQuickWidget *>(object)) {
                auto *scene = quick->rootObject() ? quick->rootObject()->window() : nullptr;
                if (scene && scene != quick->quickWindow()) {
                    if (auto *surface = QQuickRenderControl::renderWindowFor(scene))
                        return surface;
                    return scene;
                }
            }
            if (auto *widget = qobject_cast<QWidget *>(object))
                return widget->window()->windowHandle();
            if (auto *item = qobject_cast<QQuickItem *>(object)) {
                auto *scene = item->window();
                if (scene) {
                    if (auto *surface = QQuickRenderControl::renderWindowFor(scene))
                        return surface;
                }
                return scene;
            }
            if (auto *window = qobject_cast<QWindow *>(object))
                return window;
        }
        return nullptr;
    }

    bool popupIsOpen() {
        if (qobject_cast<QApplication *>(qGuiApp) && QApplication::activePopupWidget())
            return true;
        const auto windows = QGuiApplication::topLevelWindows();
        return std::any_of(windows.cbegin(), windows.cend(), [](const QWindow *window) {
            return window->isVisible() && window->type() == Qt::Popup;
        });
    }
}

ToolTip::ToolTip(const QString &title, QObject *owner)
    : QQuickWindow(), m_card(new ToolTipItem(contentItem())),
      m_opacityAnimation(new QPropertyAnimation(m_card, "opacity", this)) {
    // QObject ownership follows the control. Its native window is resolved on show.
    QObject::setParent(owner);
    if (auto *item = qobject_cast<QQuickItem *>(owner)) {
        connect(item, &QQuickItem::visibleChanged, this, [this, item] {
            if (!item->isVisible())
                hideImmediately();
        });
        connect(item, &QQuickItem::windowChanged, this, &ToolTip::hideImmediately);
    }
#if QT_CONFIG(accessibility)
    static const bool factoryInstalled = [] {
        QAccessible::installFactory(accessibleTip);
        return true;
    }();
    Q_UNUSED(factoryInstalled)
#endif
    setFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
             Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus |
             Qt::NoDropShadowWindowHint);
    auto surface = format();
    surface.setAlphaBufferSize(8);
    setFormat(surface);
    setColor(Qt::transparent);
    setWindowOpacity(0);
    m_card->setTitle(title);
    connect(m_card, &ToolTipItem::contentSizeChanged, this, [this](const QSize &size) {
        if (isVisible())
            fitContent(size, screen());
    });
    connect(m_opacityAnimation, &QPropertyAnimation::finished, this, [this] {
        if (qFuzzyIsNull(windowOpacity())) {
            hide();
            emit hideAnimationFinished();
        }
    });
    initializeAnimation();
}

ToolTip::~ToolTip() {
    if (m_watchingPopups && qGuiApp)
        qGuiApp->removeEventFilter(this);
}

QString ToolTip::title() const {
    return m_card->title();
}

void ToolTip::setTitle(const QString &text) {
    if (m_card->title() == text)
        return;
    m_card->setTitle(text);
#if QT_CONFIG(accessibility)
    notifyAccessible(this, QAccessible::NameChanged);
#endif
}

QString ToolTip::shortcutKey() const {
    return m_card->shortcutKey();
}

void ToolTip::setShortcutKey(const QString &text) {
    if (m_card->shortcutKey() == text)
        return;
    m_card->setShortcutKey(text);
#if QT_CONFIG(accessibility)
    notifyAccessible(this, QAccessible::AcceleratorChanged);
#endif
}

QStringList ToolTip::message() const {
    return m_card->message();
}

void ToolTip::setMessage(const QStringList &text) {
    if (m_card->message() == text)
        return;
    m_card->setMessage(text);
#if QT_CONFIG(accessibility)
    notifyAccessible(this, QAccessible::DescriptionChanged);
#endif
}

void ToolTip::appendMessage(const QString &text) {
    auto lines = message();
    lines.append(text);
    setMessage(lines);
}

void ToolTip::clearMessage() {
    setMessage({});
}

void ToolTip::setWindowOpacity(qreal value) {
    m_card->setOpacity(value);
}

qreal ToolTip::windowOpacity() const {
    return m_card->opacity();
}

bool ToolTip::animationEnabled() const {
    return m_animationEnabled;
}

void ToolTip::setAnimationEnabled(bool enabled) {
    if (m_animationEnabled != enabled) {
        m_animationEnabled = enabled;
        updateAnimationSettings();
    }
}

const QScreen *ToolTip::resolveScreen(const QPoint &position, const QScreen *screen) {
    if (screen)
        return screen;
    if (auto *at = QGuiApplication::screenAt(position))
        return at;
    return QGuiApplication::primaryScreen();
}

int ToolTip::pointerClearance(const QScreen *screen) {
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const qreal dpi = screen ? screen->physicalDotsPerInch() : 0;
    // Clear a fingertip by 10 mm, including screens that provide no physical size.
    return std::max(24, qRound(10 * (qIsFinite(dpi) && dpi > 0 ? dpi : 96.0) / 25.4));
}

QRect ToolTip::visibleCardGeometry() const {
    return m_card->cardRect().translated(geometry().topLeft());
}

QPoint ToolTip::positionAbove(const QPoint &anchor, const QScreen *screen, int gap) const {
    const auto card = m_card->cardRect();
    const int x = anchor.x() - card.width() / 2 - card.x();
    int y = anchor.y() - gap - card.y() - card.height();
    if (screen && y < screen->availableGeometry().top()) {
        const int below = anchor.y() + gap - card.y();
        if (below + height() <= screen->availableGeometry().bottom())
            y = below;
    }
    return {x, y};
}

QPoint ToolTip::clampToScreen(const QPoint &position, const QScreen *screen) const {
    if (!screen)
        return position;
    const QRect available = screen->availableGeometry();
    return {std::clamp(position.x(), available.left(),
                       std::max(available.left(), available.right() - width() + 1)),
            std::clamp(position.y(), available.top(),
                       std::max(available.top(), available.bottom() - height() + 1))};
}

void ToolTip::prepareWindow(const QScreen *screen, QWindow *presentation) {
    const auto *owner = qobject_cast<QWidget *>(QObject::parent());
    m_card->setTextFont(owner ? owner->font() : QGuiApplication::font());
    m_card->setLayoutDirection(owner ? owner->layoutDirection()
                                     : QGuiApplication::layoutDirection());
    if (qobject_cast<QApplication *>(qGuiApp)) {
        auto *style = owner ? owner->style() : QApplication::style();
        m_card->setLayoutSpacing(
            std::max(0, style->pixelMetric(QStyle::PM_LayoutHorizontalSpacing, nullptr, owner)),
            std::max(0, style->pixelMetric(QStyle::PM_LayoutVerticalSpacing, nullptr, owner)));
    }
    if (auto *transient = presentation ? presentation : ownerWindow(QObject::parent());
        transient != transientParent())
        setTransientParent(transient);
    if (screen && screen != this->screen())
        setScreen(const_cast<QScreen *>(screen));
    const QSize cardSize(qCeil(m_card->implicitWidth()), qCeil(m_card->implicitHeight()));
    fitContent(cardSize, screen);
}

void ToolTip::fitContent(QSize size, const QScreen *screen) {
    if (screen && !screen->availableGeometry().isEmpty())
        size = size.boundedTo(screen->availableGeometry().size());
    m_card->setSize(size);
    resize(size);
}

void ToolTip::present(const QPoint &position, const QScreen *screen) {
    if (popupIsOpen()) {
        hideImmediately();
        return;
    }
    setPosition(clampToScreen(position, screen));
    m_opacityAnimation->stop();
    if (m_animationEnabled && m_opacityAnimation->duration() > 0) {
        m_opacityAnimation->setStartValue(windowOpacity());
        m_opacityAnimation->setEndValue(1);
        m_opacityAnimation->start();
    } else {
        setWindowOpacity(1);
    }
    show();
    if (!m_watchingPopups) {
        qGuiApp->installEventFilter(this);
        m_watchingPopups = true;
    }
}

void ToolTip::showAt(const QPoint &position, QWindow *presentation) {
    const auto *screen = resolveScreen(position, nullptr);
    prepareWindow(screen, presentation);
    present(position, screen);
}

void ToolTip::showAbove(const QRect &rect) {
    const auto *screen = resolveScreen(rect.center(), nullptr);
    prepareWindow(screen);
    present(positionAbove({rect.center().x(), rect.top()}, screen, 4), screen);
}

void ToolTip::showAbovePointer(const QPoint &position, const QScreen *screen) {
    screen = resolveScreen(position, screen);
    prepareWindow(screen);
    present(positionAbove(position, screen, pointerClearance(screen)), screen);
}

void ToolTip::moveAbovePointer(const QPoint &position, const QScreen *screen) {
    screen = resolveScreen(position, screen);
    prepareWindow(screen);
    setPosition(clampToScreen(positionAbove(position, screen, pointerClearance(screen)), screen));
}

void ToolTip::moveTo(const QPoint &position) {
    setPosition(clampToScreen(position, resolveScreen(position, nullptr)));
}

void ToolTip::hideWithAnimation() {
    if (m_animationEnabled && m_opacityAnimation->duration() > 0) {
        m_opacityAnimation->stop();
        m_opacityAnimation->setStartValue(windowOpacity());
        m_opacityAnimation->setEndValue(0);
        m_opacityAnimation->start();
    } else {
        m_opacityAnimation->stop();
        setWindowOpacity(0);
        hide();
        emit hideAnimationFinished();
    }
}

void ToolTip::hideImmediately() {
    const bool wasVisible = isVisible();
    m_opacityAnimation->stop();
    setWindowOpacity(0);
    hide();
    if (wasVisible)
        emit hideAnimationFinished();
}

void ToolTip::hideEvent(QHideEvent *event) {
    if (m_watchingPopups && qGuiApp) {
        qGuiApp->removeEventFilter(this);
        m_watchingPopups = false;
    }
    QQuickWindow::hideEvent(event);
}

bool ToolTip::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Hide &&
        (watched == QObject::parent() || watched == transientParent())) {
        hideImmediately();
    } else if (event->type() == QEvent::Show && watched != this) {
        const auto *widget = qobject_cast<QWidget *>(watched);
        const auto *window = qobject_cast<QWindow *>(watched);
        if ((widget && widget->isWindow() && widget->windowType() == Qt::Popup) ||
            (window && window->type() == Qt::Popup))
            hideImmediately();
    }
    return QQuickWindow::eventFilter(watched, event);
}

void ToolTip::afterSetAnimationEnabled(bool) {
    updateAnimationSettings();
}

void ToolTip::afterSetTimeScale(double) {
    updateAnimationSettings();
}

void ToolTip::updateAnimationSettings() {
    const bool running = m_opacityAnimation->state() == QAbstractAnimation::Running;
    const auto destination = m_opacityAnimation->endValue();
    const int duration = m_animationEnabled ? getEffectiveAnimationTime(150) : 0;
    m_opacityAnimation->stop();
    m_opacityAnimation->setDuration(duration);
    if (!running)
        return;
    if (duration == 0) {
        m_opacityAnimation->setEndValue(destination);
        completeOpacityAnimation();
    } else {
        m_opacityAnimation->setStartValue(windowOpacity());
        m_opacityAnimation->setEndValue(destination);
        m_opacityAnimation->start();
    }
}

void ToolTip::completeOpacityAnimation() {
    const qreal value = m_opacityAnimation->endValue().toReal();
    setWindowOpacity(value);
    if (qFuzzyIsNull(value)) {
        hide();
        emit hideAnimationFinished();
    }
}
