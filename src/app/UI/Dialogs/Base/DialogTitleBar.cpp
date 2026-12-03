#include "DialogTitleBar.h"

#include "UI/Views/MainTitleBar/SystemWindowButton.h"
#include "UI/Views/MainTitleBar/WindowCaptionHost.h"

#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QVariantAnimation>

namespace {
    // Same leading slot as the main title bar; QWindowKit centres the three
    // traffic lights inside it.
    constexpr int kTrafficLightAreaWidth = 74;
} // namespace

DialogTitleBar::DialogTitleBar(QWidget *parent, const bool trafficLightArea)
    : QWidget(parent), m_window(parent ? parent->window() : nullptr) {
    setAttribute(Qt::WA_StyledBackground);

    m_lbTitle = new WindowCaptionHost(WindowCaptionHost::Role::Dialog, this);

    auto mainLayout = new QHBoxLayout;
    if (trafficLightArea) {
        m_trafficLightArea = new QWidget(this);
        m_trafficLightArea->setFixedWidth(kTrafficLightAreaWidth);
        m_trafficLightArea->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        mainLayout->addWidget(m_trafficLightArea);
    } else {
        mainLayout->addSpacing(16);
    }
    mainLayout->addWidget(m_lbTitle, 1);

    if (!trafficLightArea) {
        int systemButtonWidth = 48;

        m_btnClose = new SystemWindowButton(SystemWindowButton::Role::Close, this);
        m_btnClose->setFixedSize(systemButtonWidth, 32);

        connect(m_btnClose, &SystemWindowButton::clicked, this, &DialogTitleBar::closeTriggered);
        mainLayout->addWidget(m_btnClose);
    }

    mainLayout->setSpacing(0);
    mainLayout->setContentsMargins(0, 0, 0, 0);

    setLayout(mainLayout);
    setFixedHeight(32);

    m_opacityEffect = new QGraphicsOpacityEffect(this);
    setGraphicsEffect(m_opacityEffect);
    m_animation = new QVariantAnimation(this);
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_animation, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) { m_opacityEffect->setOpacity(value.toDouble()); });
    initializeAnimation();

    if (m_window)
        m_window->installEventFilter(this);
}

SystemWindowButton *DialogTitleBar::closeButton() const {
    return m_btnClose;
}

QWidget *DialogTitleBar::trafficLightArea() const {
    return m_trafficLightArea;
}

SystemWindowButton *DialogTitleBar::systemButtonAt(const QPointF &windowPos) const {
    if (!m_btnClose || m_btnClose->isHidden())
        return nullptr;
    const QRect geo(m_btnClose->mapTo(m_window, QPoint(0, 0)), m_btnClose->size());
    if (windowPos.y() >= geo.top() && windowPos.y() < geo.bottom() &&
        windowPos.x() >= geo.left())
        return m_btnClose;
    return nullptr;
}

void DialogTitleBar::setTitle(const QString &title) const {
    m_lbTitle->setTitle(title);
}

bool DialogTitleBar::eventFilter(QObject *watched, QEvent *event) {
    if (watched != m_window)
        return QWidget::eventFilter(watched, event);

    if (event->type() == QEvent::WindowTitleChange) {
        setTitle(m_window->windowTitle());
    } else if (event->type() == QEvent::WindowActivate) {
        setActiveStyle(true);
    } else if (event->type() == QEvent::WindowDeactivate) {
        setActiveStyle(false);
    }

    return QWidget::eventFilter(watched, event);
}

void DialogTitleBar::afterSetAnimationEnabled(bool enabled) {
    Q_UNUSED(enabled)
    updateAnimationSettings();
}

void DialogTitleBar::afterSetTimeScale(double scale) {
    Q_UNUSED(scale)
    updateAnimationSettings();
}

void DialogTitleBar::setActiveStyle(bool active) {
    m_targetActive = active;
    m_animation->stop();
    m_animation->setStartValue(m_opacityEffect->opacity());
    const auto targetOpacity = active ? 1.0 : 0.5;
    const auto duration = getEffectiveAnimationTime(active ? 100 : 300);
    m_animation->setEndValue(targetOpacity);
    m_animation->setDuration(duration);
    if (duration == 0) {
        m_opacityEffect->setOpacity(targetOpacity);
        return;
    }
    m_animation->start();
}

void DialogTitleBar::updateAnimationSettings() {
    if (m_animation->state() == QAbstractAnimation::Running)
        setActiveStyle(m_targetActive);
}
