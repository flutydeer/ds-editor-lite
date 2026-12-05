#include "DialogTitleBar.h"

#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/WindowControlAppearance.h"
#include <lite/GUI/Utils/QuickWidgetOrigin.h>
#include <QEvent>
#include <QQuickItem>

DialogTitleBar::DialogTitleBar(QWidget *parent, bool trafficLightArea)
    : QQuickWidget(&sharedEditorQmlEngine(), parent),
      m_window(parent ? parent->window() : nullptr), m_nativeArea(new QWidget(this)),
      m_trafficLights(trafficLightArea) {
    registerScreenControls();
    setFixedHeight(32);
    setFocusPolicy(Qt::StrongFocus);
    setResizeMode(SizeRootObjectToView);
    setInitialProperties({{"nativeFrame", false}, {"trafficLights", m_trafficLights},
                          {"windowActive", !m_window || m_window->isActiveWindow()},
                          {"captionText", m_window ? m_window->windowTitle() : QString()}});
    setSource(QUrl(QStringLiteral("qrc:/ui/DialogWindow.qml")));
    auto *shell = rootObject();
    if (!shell)
        qFatal("The dialog title bar could not be loaded");
    observeQuickWidgetOrigin(*this, *shell, [shell](QPointF origin) {
        shell->setProperty("windowOrigin", origin);
    });
    // QWindowKit associates a QWidget rectangle with the native caption button.
    // Pointer input and all painting belong to the Quick scene underneath it.
    m_nativeArea->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_nativeArea->setAttribute(Qt::WA_NoSystemBackground);
    m_nativeArea->setFocusPolicy(Qt::NoFocus);
    auto *nativeItem = shell->property(m_trafficLights ? "trafficArea" : "closeButton").value<QQuickItem *>();
    connect(nativeItem, &QQuickItem::xChanged, this, &DialogTitleBar::updateNativeArea);
    connect(nativeItem, &QQuickItem::widthChanged, this, &DialogTitleBar::updateNativeArea);
    connect(nativeItem, &QQuickItem::heightChanged, this, &DialogTitleBar::updateNativeArea);
    updateNativeArea();
    connect(shell, SIGNAL(closeRequested()), this, SIGNAL(closeTriggered()), Qt::QueuedConnection);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &DialogTitleBar::updateAppearance);
    if (m_window)
        m_window->installEventFilter(this);
    initializeAnimation();
}

QWidget *DialogTitleBar::closeButton() const {
    return m_trafficLights ? nullptr : m_nativeArea;
}

QWidget *DialogTitleBar::trafficLightArea() const {
    return m_trafficLights ? m_nativeArea : nullptr;
}

bool DialogTitleBar::containsCloseButton(const QPointF &windowPos) const {
    if (m_trafficLights || !m_window)
        return false;
    const QRect rect(m_nativeArea->mapTo(m_window, QPoint()), m_nativeArea->size());
    return windowPos.y() >= rect.top() && windowPos.y() < rect.top() + rect.height() &&
           windowPos.x() >= rect.left();
}

QSize DialogTitleBar::sizeHint() const {
    const auto text = m_window ? m_window->windowTitle() : QString();
    return {fontMetrics().horizontalAdvance(text) + (m_trafficLights ? 74 : 64), 32};
}

void DialogTitleBar::updateNativeArea() {
    if (auto *shell = rootObject()) {
        auto *item = shell->property(m_trafficLights ? "trafficArea" : "closeButton").value<QQuickItem *>();
        m_nativeArea->setGeometry(item->mapRectToScene(item->boundingRect()).toAlignedRect());
    }
}

void DialogTitleBar::resizeEvent(QResizeEvent *event) {
    QQuickWidget::resizeEvent(event);
    updateNativeArea();
}

bool DialogTitleBar::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_window) {
        if (event->type() == QEvent::WindowTitleChange) {
            rootObject()->setProperty("captionText", m_window->windowTitle());
            updateGeometry();
        } else if (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate) {
            rootObject()->setProperty("windowActive", event->type() == QEvent::WindowActivate);
        }
    }
    return QQuickWidget::eventFilter(watched, event);
}

void DialogTitleBar::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::LanguageChange ||
        event->type() == QEvent::DevicePixelRatioChange)
        updateAppearance();
}

void DialogTitleBar::updateAppearance() {
    if (auto *shell = rootObject())
        setClearColor(updateDialogTitleAppearance(*shell, font(),
                                                  animationEnabled() ? animationTimeScale() : 0,
                                                  devicePixelRatioF()));
}
