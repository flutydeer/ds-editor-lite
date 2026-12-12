#include "QuickDialogWindow.h"

#include "Model/AppOptions/AppOptions.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/WindowControlAppearance.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QCloseEvent>
#include <QEventLoop>
#include <QGuiApplication>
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
    const auto context = ObjectContext::of(owner);
    const SingletonRegistry::Scope scope(context ? context : SingletonRegistry::current());
    ObjectContext::bind(this);
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    if (owner) {
        setScreen(owner->screen());
        setTransientParent(owner);
        setIcon(owner->icon());
        connect(owner, &QObject::destroyed, this, &QuickDialogWindow::dismissWindow);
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
                          {QStringLiteral("showCloseButton"), flags().testFlag(Qt::WindowCloseButtonHint)},
                          {QStringLiteral("windowActive"), QGuiApplication::focusWindow() == this}});
    setSource(QUrl(QStringLiteral("qrc:/ui/DialogWindow.qml")));
    if (!rootObject())
        qFatal("The dialog window could not be loaded");
    connect(rootObject(), SIGNAL(closeRequested()), this, SLOT(close()), Qt::QueuedConnection);
    if (!m_nativeFrame && QGuiApplication::platformName() != QStringLiteral("windows"))
        installCustomFrame();
    updateAppearance();
}

QQuickItem *QuickDialogWindow::titleBarItem() const {
    return rootObject() ? rootObject()->property("titleBar").value<QQuickItem *>() : nullptr;
}

qreal QuickDialogWindow::titleBarHeight() const {
    const auto *bar = titleBarItem();
    return bar ? bar->height() : 0;
}

int QuickDialogWindow::focusedCommand(int fallback) const {
    const auto *focus = activeFocusItem();
    const auto id = focus ? focus->property("commandId") : QVariant{};
    return id.isValid() ? id.toInt() : fallback;
}

void QuickDialogWindow::installCustomFrame() {
    auto *agent = new QWK::QuickWindowAgent(this);
    agent->setup(this);
    agent->setTitleBar(titleBarItem());
#ifdef Q_OS_MAC
    agent->setParent(rootObject());
    agent->setSystemButtonArea(rootObject()->property("trafficArea").value<QQuickItem *>());
    WindowFrameUtils::mergeTitleBarIntoContent(*this);
#else
    agent->setSystemButton(QWK::WindowAgentBase::Close,
                           rootObject()->property("closeButton").value<QQuickItem *>());
#endif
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
    m_body = createEditorSceneItem(*engine(), *pane, source, properties);
    return m_body;
}

bool QuickDialogWindow::runModal() {
    if (m_modalLoop)
        return false;
    QEventLoop loop;
    m_modalLoop = &loop;
    const auto originalModality = modality();
    if (originalModality == Qt::NonModal)
        setModality(Qt::ApplicationModal);
    const WindowDialogs::DialogExecution execution(this);
    connect(this, &QObject::destroyed, &loop, &QEventLoop::quit);
    QPointer<QuickDialogWindow> guard(this);
    show();
    if (guard && isVisible())
        loop.exec(QEventLoop::DialogExec);
    if (!guard)
        return false;
    m_modalLoop = nullptr;
    if (originalModality == Qt::NonModal)
        setModality(originalModality);
    return !guard.isNull();
}

void QuickDialogWindow::dismissWindow() {
    if (!isVisible())
        return;
    QPointer<QuickDialogWindow> guard(this);
    QPointer<QWindow> owner = transientParent();
    const auto *focused = QGuiApplication::focusWindow();
    const bool returnFocus = owner && isModal() &&
        (focused == this || (focused && isAncestorOf(focused, QWindow::IncludeTransients)));
    // Hiding ends the native modal session and preserves the platform window for reopening.
    hide();
    focused = QGuiApplication::focusWindow();
    if (returnFocus && owner && owner->isVisible() && !WindowDialogs::blockingWindow(*owner) &&
        (!focused || focused == this || !focused->isVisible() ||
         focused->isAncestorOf(owner, QWindow::IncludeTransients)))
        owner->requestActivate();
    if (guard)
        emit closed();
}

void QuickDialogWindow::showEvent(QShowEvent *event) {
    QQuickView::showEvent(event);
    if (m_projectModal && !m_modalScope)
        m_modalScope = std::make_unique<WindowDialogs::ProjectModalScope>(*this, this);
    if (!m_placed) {
        m_placed = true;
        if (!m_nativeFrame && rootObject() &&
            QGuiApplication::platformName() == QStringLiteral("windows")) {
            // Keep the client size Windows allocated when replacing the native caption
            // before the first presentation.
            const auto allocatedClient = size();
            installCustomFrame();
            if (windowState() == Qt::WindowNoState)
                resize(allocatedClient);
        }
        placeInitialWindow();
    }
    WindowFrameUtils::applyFrameEffects(*this);
    if (!m_nativeFrame)
        WindowFrameUtils::mergeTitleBarIntoContent(*this);
}

void QuickDialogWindow::placeInitialWindow() {
    WindowDialogs::centerOnOwner(*this);
}

void QuickDialogWindow::setShowWithoutActivating() {
    // This platform hint suppresses initial activation while keeping the window focusable.
    setProperty("_q_showWithoutActivating", true);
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
    // QWindow delivers Hide after updating the native modal session.
    if (m_modalLoop)
        m_modalLoop->quit();
    m_modalScope.reset();
    QQuickView::hideEvent(event);
}

void QuickDialogWindow::closeEvent(QCloseEvent *event) {
    QQuickView::closeEvent(event);
    if (event->isAccepted())
        dismissWindow();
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
