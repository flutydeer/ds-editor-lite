#include "QuickDialogWindow.h"

#include "Model/AppOptions/AppOptions.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/WindowControlAppearance.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QWKQuick/quickwindowagent.h>

QuickDialogWindow::QuickDialogWindow(WindowDialogs::Owner owner) {
    initialize(owner);
}

QuickDialogWindow::QuickDialogWindow(QQmlEngine &engine, WindowDialogs::Owner owner)
    : QQuickView(&engine, nullptr) {
    initialize(owner);
}

QuickDialogWindow::~QuickDialogWindow() = default;

void QuickDialogWindow::initialize(WindowDialogs::Owner owner) {
    if (!owner)
        owner = WindowDialogs::defaultOwner();
    const auto context = ObjectContext::of(owner.object());
    const SingletonRegistry::Scope scope(context ? context : SingletonRegistry::current());
    ObjectContext::bind(this);
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    if (auto *widget = owner.widget(); widget && !owner.window())
        widget->window()->winId();
    if (auto *parentWindow = owner.window()) {
        setScreen(parentWindow->screen());
        setTransientParent(parentWindow);
        setIcon(parentWindow->icon());
        connect(owner.object(), &QObject::destroyed, this, [this] {
            if (isVisible()) {
                hide();
                emit closed();
            }
        });
    }
    m_nativeFrame = appOptions->appearance()->effectiveUseNativeFrame();
    Qt::WindowFlags flags = Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                            Qt::WindowCloseButtonHint;
#ifdef Q_OS_MAC
    if (!m_nativeFrame)
        flags |= Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint;
#endif
    setFlags(flags);
    registerScreenControls();
    installEditorQuickIcons(*engine());
    setResizeMode(SizeRootObjectToView);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &QuickDialogWindow::updateAppearance);
    initializeAnimation();
}

void QuickDialogWindow::initializeScene() {
    // Window.window exposes this object to QML. Load the shell after the derived
    // dialog's meta-object is available, including its form properties and slots.
    setInitialProperties({{QStringLiteral("nativeFrame"), m_nativeFrame},
                          {QStringLiteral("windowActive"), QGuiApplication::focusWindow() == this}});
    setSource(QUrl(QStringLiteral("qrc:/ui/DialogWindow.qml")));
    if (!rootObject())
        qFatal("The dialog window could not be loaded");
    connect(rootObject(), SIGNAL(closeRequested()), this, SLOT(close()), Qt::QueuedConnection);
    if (!m_nativeFrame) {
        auto *agent = new QWK::QuickWindowAgent(this);
        agent->setup(this);
        agent->setTitleBar(rootObject()->property("titleBar").value<QQuickItem *>());
#ifdef Q_OS_MAC
        agent->setSystemButtonArea(rootObject()->property("trafficArea").value<QQuickItem *>());
        WindowFrameUtils::mergeTitleBarIntoContent(*this);
#else
        agent->setSystemButton(QWK::WindowAgentBase::Close,
                               rootObject()->property("closeButton").value<QQuickItem *>());
#ifdef Q_OS_WIN
        // Install the non-client frame before the form requests its initial client size.
        create();
#endif
#endif
    }
    updateAppearance();
}

void QuickDialogWindow::updateAppearance() {
    auto *shell = rootObject();
    if (!shell)
        return;
    setColor(updateDialogTitleAppearance(*shell, QGuiApplication::font(),
                                         animationEnabled() ? animationTimeScale() : 0,
                                         devicePixelRatio()));
    if (handle())
        WindowFrameUtils::applyFrameEffects(*this);
}

QQuickItem *QuickDialogWindow::setBodySource(const QUrl &source, const QVariantMap &properties) {
    delete m_body;
    m_body = nullptr;
    if (source.isEmpty())
        return nullptr;
    if (!rootObject())
        initializeScene();
    auto *pane = rootObject()->property("bodyPane").value<QQuickItem *>();
    QQmlComponent component(engine(), source, QQmlComponent::PreferSynchronous);
    auto *object = component.beginCreate(engine()->rootContext());
    m_body = qobject_cast<QQuickItem *>(object);
    if (!m_body)
        qFatal("Cannot load dialog body %s: %s", qPrintable(source.toString()),
               qPrintable(component.errorString()));
    m_body->setParent(pane);
    m_body->setParentItem(pane);
    m_body->setSize(pane->size());
    component.setInitialProperties(m_body, properties);
    component.completeCreate();
    if (component.isError())
        qFatal("Cannot initialize dialog body: %s", qPrintable(component.errorString()));
    const auto resize = [pane, body = m_body] { body->setSize(pane->size()); };
    connect(pane, &QQuickItem::widthChanged, m_body, resize);
    connect(pane, &QQuickItem::heightChanged, m_body, resize);
    resize();
    return m_body;
}

void QuickDialogWindow::showEvent(QShowEvent *event) {
    QQuickView::showEvent(event);
    if (m_projectModal && !m_modalScope)
        m_modalScope = std::make_unique<WindowDialogs::ProjectModalScope>(*this, this);
    if (!m_placed) {
        m_placed = true;
        WindowDialogs::centerOnOwner(*this);
    }
    WindowFrameUtils::applyFrameEffects(*this);
    if (!m_nativeFrame)
        WindowFrameUtils::mergeTitleBarIntoContent(*this);
}

void QuickDialogWindow::setProjectModal() {
    m_projectModal = true;
    setModality(Qt::WindowModal);
}

void QuickDialogWindow::hideEvent(QHideEvent *event) {
    m_modalScope.reset();
    QQuickView::hideEvent(event);
}

void QuickDialogWindow::closeEvent(QCloseEvent *event) {
    QQuickView::closeEvent(event);
    if (event->isAccepted())
        emit closed();
}

bool QuickDialogWindow::event(QEvent *event) {
    const auto result = QQuickView::event(event);
    if (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate) {
        const bool active = event->type() == QEvent::WindowActivate;
        if (auto *shell = rootObject())
            shell->setProperty("windowActive", active);
        if (active && !m_nativeFrame)
            WindowFrameUtils::mergeTitleBarIntoContent(*this);
    }
    if (event->type() == QEvent::ApplicationFontChange ||
        event->type() == QEvent::DevicePixelRatioChange || event->type() == QEvent::LanguageChange)
        updateAppearance();
    return result;
}
