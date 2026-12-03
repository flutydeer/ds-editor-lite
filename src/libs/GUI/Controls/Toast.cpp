#include <lite/GUI/Controls/Toast.h>

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/ImageUtils.h>
#include <lite/GUI/Utils/WindowDialogs.h>

#include <QAccessible>
#include <QApplication>
#include <QPainter>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QScreen>
#include <QSurfaceFormat>

namespace {
    constexpr int toastTop = 96;
    constexpr int shadowMargin = 16;
    constexpr int shadowOffset = 8;
    constexpr int shadowBlur = 36;
    constexpr int cornerRadius = 6;
    constexpr int animationTime = 300;
    constexpr QMargins textMargins(12, 8, 12, 8);

    struct ToastColors {
        QColor background;
        QColor text;
        QColor border;
        QColor shadow;
    };

    ToastColors toastColors(const ThemeManager *theme) {
        const auto palette = QGuiApplication::palette();
        const auto color = [theme](const char *token, const QColor &fallback) {
            const auto themeColor = theme ? theme->semanticColor(QString::fromLatin1(token))
                                          : QColor();
            return themeColor.isValid() ? themeColor : fallback;
        };
        return {color("toast.background", palette.color(QPalette::ToolTipBase)),
                color("toast.text", palette.color(QPalette::ToolTipText)),
                color("toast.border", palette.color(QPalette::Mid)),
                color("shadow.popup", QColor(0, 0, 0, 32))};
    }

    class ToastCard final : public QQuickPaintedItem {
    public:
        ToastCard(QQuickWindow &window, const QString &text, const QFont &font,
                  ThemeManager *theme)
            : QQuickPaintedItem(window.contentItem()), m_text(text), m_font(font) {
            m_font.setPointSizeF(10.5);
            const auto syncSize = [this] { setSize(parentItem()->size()); };
            connect(parentItem(), &QQuickItem::widthChanged, this, syncSize);
            connect(parentItem(), &QQuickItem::heightChanged, this, syncSize);
            syncSize();
            const auto syncTheme = [this, theme] {
                m_colors = toastColors(theme);
                m_shadow = {};
                update();
            };
            if (theme)
                connect(theme, &ThemeManager::themeChanged, this, syncTheme);
            syncTheme();
        }

        QSize sizeForScreen(int availableWidth) const {
            constexpr int horizontalPadding =
                2 * shadowMargin + textMargins.left() + textMargins.right();
            constexpr int verticalPadding =
                2 * shadowMargin + textMargins.top() + textMargins.bottom();
            const QFontMetrics metrics(m_font);
            const auto maxWidth = qMax(1, availableWidth - horizontalPadding);
            const auto bounds =
                metrics.boundingRect(QRect(0, 0, maxWidth, 0), Qt::TextWordWrap, m_text);
            return {qMin(maxWidth, bounds.width()) + horizontalPadding,
                    qMax(metrics.height(), bounds.height()) + verticalPadding};
        }

        void paint(QPainter *painter) override {
            const auto card = boundingRect().adjusted(shadowMargin, shadowMargin,
                                                      -shadowMargin, -shadowMargin);
            const auto dpr = window()->effectiveDevicePixelRatio();
            const auto pixelSize = (size() * dpr).toSize();
            if (m_shadow.size() != pixelSize || m_shadow.devicePixelRatio() != dpr) {
                QImage mask(pixelSize, QImage::Format_ARGB32_Premultiplied);
                mask.setDevicePixelRatio(dpr);
                mask.fill(Qt::transparent);
                QPainter shape(&mask);
                shape.setRenderHint(QPainter::Antialiasing);
                shape.setPen(Qt::NoPen);
                shape.setBrush(Qt::white);
                shape.drawRoundedRect(card.translated(0, shadowOffset), cornerRadius, cornerRadius);
                shape.end();
                m_shadow = ImageUtils::blurredAlpha(std::move(mask), shadowBlur * dpr,
                                                    m_colors.shadow);
            }
            painter->drawImage(QPointF(), m_shadow);
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(m_colors.border);
            painter->setBrush(m_colors.background);
            painter->drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), cornerRadius, cornerRadius);
            painter->setFont(m_font);
            painter->setPen(m_colors.text);
            painter->drawText(card.marginsRemoved(textMargins),
                              Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, m_text);
        }

    private:
        const QString m_text;
        QFont m_font;
        ToastColors m_colors;
        QImage m_shadow;
    };
}

Toast::Toast(QObject *parent) : QObject(parent) {
    m_keepOnScreenTimer.setInterval(1500);
    m_keepOnScreenTimer.setSingleShot(true);
    connect(&m_keepOnScreenTimer, &QTimer::timeout, this, &Toast::hideToast);

    m_opacityAnimation.setPropertyName("opacity");
    m_opacityAnimation.setEasingCurve(QEasingCurve::InOutCubic);
    connect(&m_opacityAnimation, &QPropertyAnimation::finished, this, [this] {
        if (m_hiding)
            finishCurrentToast();
    });

    m_posAnimation.setPropertyName("y");
    m_posAnimation.setEasingCurve(QEasingCurve::OutQuart);
    initializeAnimation();
}

Toast::~Toast() {
    destroyCurrentToast();
}

LITE_SINGLETON_IMPLEMENT_INSTANCE(Toast)

void Toast::setGlobalContext(QWidget *context) {
    if (auto *window = qobject_cast<QQuickWindow *>(WindowDialogs::presentationWindow(context))) {
        setPresentationWindow(window);
    } else if (auto *toast = instance()) {
        toast->setContext(context);
    }
}

void Toast::setPresentationWindow(QQuickWindow *window) {
    if (auto *toast = instance())
        toast->setContext(window);
}

void Toast::setContext(QObject *context) {
    if (m_context == context && context)
        return;
    if (m_context) {
        m_context->removeEventFilter(this);
        disconnect(m_contextDestroyed);
    }
    if (m_context || !context)
        m_queue.clear();
    destroyCurrentToast();
    m_context = context;
    if (context) {
        context->installEventFilter(this);
        m_contextDestroyed = connect(context, &QObject::destroyed, this, [this] {
            m_queue.clear();
            destroyCurrentToast();
        });
    }
    showNextToast();
}

void Toast::show(const QString &message) {
    if (auto *toast = instance()) {
        toast->m_queue.enqueue(message);
        toast->showNextToast();
    }
}

QWindow *Toast::ownerWindow() const {
    if (const auto *widget = qobject_cast<QWidget *>(m_context.data()))
        return WindowDialogs::presentationWindow(widget);
    return qobject_cast<QWindow *>(m_context.data());
}

bool Toast::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_context) {
        switch (event->type()) {
            case QEvent::Show:
                showNextToast();
                break;
            case QEvent::Move:
            case QEvent::Resize:
                if (auto *owner = ownerWindow(); m_toastWindow && owner) {
                    m_posAnimation.stop();
                    m_toastWindow->setPosition(targetPos(*owner));
                }
                break;
            case QEvent::Hide:
                destroyCurrentToast();
                break;
            case QEvent::WindowStateChange:
                if (const auto *owner = ownerWindow();
                    owner && owner->windowStates().testFlag(Qt::WindowMinimized)) {
                    destroyCurrentToast();
                } else {
                    showNextToast();
                }
                break;
            default:
                break;
        }
    }
    return QObject::eventFilter(watched, event);
}

QPoint Toast::targetPos(const QWindow &owner) const {
    const auto bounds = owner.geometry();
    return {bounds.x() + (bounds.width() - m_toastWindow->width()) / 2,
            bounds.y() + toastTop};
}

void Toast::showNextToast() {
    auto *owner = ownerWindow();
    if (m_toastWindow || !owner || !owner->isVisible() ||
        owner->windowStates().testFlag(Qt::WindowMinimized) || m_queue.count() == 0)
        return;

    const auto text = m_queue.dequeue();
    auto *window = new QQuickWindow;
    window->QObject::setParent(this);
    window->setObjectName(QStringLiteral("toast"));
    window->setTitle(text);
    window->setFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                     Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus |
                     Qt::NoDropShadowWindowHint);
    auto *blocker = WindowDialogs::blockingWindow(*owner);
    window->setTransientParent(blocker && owner->isAncestorOf(blocker) ? blocker : owner);
    window->setScreen(owner->screen());
    auto format = window->format();
    format.setAlphaBufferSize(8);
    window->setFormat(format);
    window->setColor(Qt::transparent);
    window->setOpacity(0);
    auto *card = new ToastCard(*window, text, QGuiApplication::font(), ThemeManager::instance());
    const auto *screen = window->screen();
    const auto availableWidth = screen ? screen->availableGeometry().width() : owner->width();
    window->resize(card->sizeForScreen(availableWidth));

    m_toastWindow = window;
    const auto position = targetPos(*owner);
    const auto start = m_posAnimation.duration() == 0 ? position : position - QPoint(0, 32);
    window->setPosition(start);
    window->show();

    m_posAnimation.setTargetObject(window);
    m_posAnimation.setStartValue(start.y());
    m_posAnimation.setEndValue(position.y());
    if (m_posAnimation.duration() != 0)
        m_posAnimation.start();

    m_opacityAnimation.setTargetObject(window);
    m_opacityAnimation.setStartValue(0.0);
    m_opacityAnimation.setEndValue(1.0);
    if (m_opacityAnimation.duration() == 0)
        window->setOpacity(1);
    else
        m_opacityAnimation.start();
    m_keepOnScreenTimer.start();

#if QT_CONFIG(accessibility)
    if (QAccessible::isActive()) {
        QAccessibleAnnouncementEvent announcement(window, text);
        QAccessible::updateAccessibility(&announcement);
    }
#endif
}

void Toast::hideToast() {
    if (!m_toastWindow || m_hiding)
        return;
    m_keepOnScreenTimer.stop();
    m_hiding = true;
    m_opacityAnimation.stop();
    if (m_opacityAnimation.duration() == 0) {
        finishCurrentToast();
        return;
    }
    m_opacityAnimation.setStartValue(m_toastWindow->opacity());
    m_opacityAnimation.setEndValue(0.0);
    m_opacityAnimation.start();
}

void Toast::destroyCurrentToast() {
    m_keepOnScreenTimer.stop();
    m_posAnimation.stop();
    m_opacityAnimation.stop();
    m_hiding = false;
    if (auto *window = m_toastWindow.data()) {
        m_toastWindow.clear();
        window->hide();
        delete window;
    }
}

void Toast::finishCurrentToast() {
    destroyCurrentToast();
    showNextToast();
}

void Toast::afterSetAnimationEnabled(bool) {
    updateAnimationSettings();
}

void Toast::afterSetTimeScale(double) {
    updateAnimationSettings();
}

void Toast::updateAnimationSettings() {
    const auto duration = getEffectiveAnimationTime(animationTime);
    for (auto *animation : {&m_posAnimation, &m_opacityAnimation}) {
        const bool running = animation->state() == QAbstractAnimation::Running;
        animation->stop();
        animation->setDuration(duration);
        if (!running || !m_toastWindow)
            continue;
        const auto current = m_toastWindow->property(animation->propertyName().constData());
        if (duration == 0) {
            m_toastWindow->setProperty(animation->propertyName().constData(), animation->endValue());
            continue;
        }
        animation->setStartValue(current);
        animation->start();
    }
    if (m_hiding && duration == 0)
        finishCurrentToast();
}
