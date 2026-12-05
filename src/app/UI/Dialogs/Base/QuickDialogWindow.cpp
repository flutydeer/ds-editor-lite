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
#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QWKQuick/quickwindowagent.h>

QuickDialogWindow::QuickDialogWindow(WindowDialogs::Owner owner) {
    initialize(owner, Frame::Application);
}

QuickDialogWindow::QuickDialogWindow(QQmlEngine &engine, WindowDialogs::Owner owner, Frame frame)
    : QQuickView(&engine, nullptr) {
    initialize(owner, frame);
}

QuickDialogWindow::~QuickDialogWindow() = default;

void QuickDialogWindow::initialize(WindowDialogs::Owner owner, Frame frame) {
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
        connect(owner.object(), &QObject::destroyed, this, &QuickDialogWindow::dismissWindow);
    }
    m_nativeFrame = frame == Frame::Native || appOptions->appearance()->effectiveUseNativeFrame();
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
    m_body = createPaneItem(*pane, source, properties);
    return m_body;
}

QQuickItem *QuickDialogWindow::createPaneItem(QQuickItem &pane, const QUrl &source,
                                            const QVariantMap &properties) {
    QQmlComponent component(engine(), source, QQmlComponent::PreferSynchronous);
    auto *object = component.beginCreate(engine()->rootContext());
    auto *item = qobject_cast<QQuickItem *>(object);
    if (!item)
        qFatal("Cannot load dialog body %s: %s", qPrintable(source.toString()),
               qPrintable(component.errorString()));
    item->setParent(&pane);
    item->setParentItem(&pane);
    item->setSize(pane.size());
    component.setInitialProperties(item, properties);
    component.completeCreate();
    if (component.isError())
        qFatal("Cannot initialize dialog body: %s", qPrintable(component.errorString()));
    const auto resize = [&pane, item] { item->setSize(pane.size()); };
    connect(&pane, &QQuickItem::widthChanged, item, resize);
    connect(&pane, &QQuickItem::heightChanged, item, resize);
    resize();
    return item;
}

bool QuickDialogWindow::runModal() {
    if (m_executing)
        return false;
    m_executing = true;
    const auto originalModality = modality();
    if (originalModality == Qt::NonModal)
        setModality(Qt::ApplicationModal);
    const WindowDialogs::DialogExecution execution(this);
    QEventLoop loop;
    connect(this, &QObject::destroyed, &loop, &QEventLoop::quit);
    connect(this, &QWindow::visibleChanged, &loop, [&loop](bool visible) {
        if (!visible)
            loop.quit();
    });
    QPointer<QuickDialogWindow> guard(this);
    show();
    if (guard && isVisible())
        loop.exec(QEventLoop::DialogExec);
    if (!guard)
        return false;
    m_executing = false;
    if (originalModality == Qt::NonModal)
        setModality(originalModality);
    return !guard.isNull();
}

void QuickDialogWindow::dismissWindow() {
    if (!isVisible())
        return;
    QPointer<QuickDialogWindow> guard(this);
    // Hiding ends the native modal session and preserves the platform window for reopening.
    hide();
    if (guard)
        emit closed();
}

void QuickDialogWindow::showEvent(QShowEvent *event) {
    QQuickView::showEvent(event);
    if (m_projectModal && !m_modalScope)
        m_modalScope = std::make_unique<WindowDialogs::ProjectModalScope>(*this, this);
    if (!m_placed) {
        m_placed = true;
        placeInitialWindow();
    }
    WindowFrameUtils::applyFrameEffects(*this);
    if (!m_nativeFrame)
        WindowFrameUtils::mergeTitleBarIntoContent(*this);
}

void QuickDialogWindow::placeInitialWindow() {
    WindowDialogs::centerOnOwner(*this);
}

void QuickDialogWindow::setProjectModal(bool enabled) {
    m_projectModal = enabled;
    setModality(enabled ? Qt::WindowModal : Qt::NonModal);
    if (!enabled)
        m_modalScope.reset();
    else if (isVisible() && !m_modalScope)
        m_modalScope = std::make_unique<WindowDialogs::ProjectModalScope>(*this, this);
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
    const auto context = ObjectContext::of(this);
    const SingletonRegistry::Scope scope(context ? context : SingletonRegistry::current());
    const QPointer<QuickDialogWindow> guard(this);
    const auto result = QQuickView::event(event);
    if (!guard)
        return result;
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
