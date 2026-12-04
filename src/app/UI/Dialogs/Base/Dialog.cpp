#include "Dialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QCoreApplication>
#include <QApplication>
#include <lite/Support/ObjectContext.h>
#include <QMouseEvent>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QWKWidgets/widgetwindowagent.h>
#include <QWindow>
#ifdef Q_OS_WIN
#  include <QAbstractNativeEventFilter>
#  include <qt_windows.h>
#endif

#include "DialogTitleBar.h"
#include "DialogHeader.h"
#include "DialogFooterItem.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "Model/AppOptions/AppOptions.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/PlatformDialogButtonBox.h>
#include "UI/Views/MainTitleBar/SystemWindowButton.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/GUI/Utils/WindowDialogs.h>

QPointer<QWidget> Dialog::m_globalParent;

// The other editor is an independent top-level window, outside Qt's window-modal hierarchy.
class Dialog::BlockedPeer final : public QObject
#ifdef Q_OS_WIN
    , public QAbstractNativeEventFilter
#endif
{
public:
    BlockedPeer(QWidget *peer, Dialog *dialog) : m_peer(peer), m_dialog(dialog) {
        peer->installEventFilter(this);
        if (auto *handle = WindowDialogs::presentationWindow(peer))
            handle->installEventFilter(this);
#ifdef Q_OS_WIN
        qApp->installNativeEventFilter(this);
#endif
        peer->setEnabled(false);
    }

    ~BlockedPeer() override {
#ifdef Q_OS_WIN
        qApp->removeNativeEventFilter(this);
#endif
        if (m_peer) {
            m_peer->removeEventFilter(this);
            if (auto *handle = WindowDialogs::presentationWindow(m_peer))
                handle->removeEventFilter(this);
            m_peer->setEnabled(true);
        }
    }

private:
    void presentDialog() const {
        auto *target = WindowDialogs::blockingWindow(m_dialog);
        if (!target)
            target = m_dialog->windowHandle();
        if (!target)
            return;
        target->raise();
        target->requestActivate();
#ifdef Q_OS_WIN
        // Flash the blocked peer's dialog even when it already has keyboard focus.
        if (QGuiApplication::platformName() == QStringLiteral("windows")) {
            FLASHWINFO flash{sizeof(FLASHWINFO), reinterpret_cast<HWND>(target->winId()),
                             FLASHW_CAPTION, 3, 0};
            FlashWindowEx(&flash);
        }
#else
        target->alert(1000);
#endif
    }

    bool eventFilter(QObject *watched, QEvent *event) override {
        switch (event->type()) {
            case QEvent::WinIdChange:
                if (watched == m_peer)
                    if (auto *handle = WindowDialogs::presentationWindow(m_peer))
                        handle->installEventFilter(this);
                break;
            case QEvent::MouseButtonPress:
            case QEvent::NonClientAreaMouseButtonPress:
            case QEvent::TouchBegin:
            case QEvent::TabletPress:
                presentDialog();
                event->accept();
                return true;
            case QEvent::Close:
                presentDialog();
                event->ignore();
                return true;
            case QEvent::WindowActivate:
                // The window manager may activate a frame without delivering a client click.
                if (watched == m_peer || watched == WindowDialogs::presentationWindow(m_peer)) {
                    QTimer::singleShot(0, this, [this] {
                        if (m_peer && QGuiApplication::focusWindow() == WindowDialogs::presentationWindow(m_peer))
                            presentDialog();
                    });
                }
                break;
            default:
                break;
        }
        return false;
    }

#ifdef Q_OS_WIN
    bool nativeEventFilter(const QByteArray &type, void *message, qintptr *result) override {
        if (type != "windows_generic_MSG" || !m_peer)
            return false;
        const auto *msg = static_cast<const MSG *>(message);
        // Eat the initiating press before DefWindowProc can drag, minimize or close the peer.
        if (msg->message != WM_MOUSEACTIVATE ||
            !WindowDialogs::presentationWindow(m_peer) ||
            static_cast<WId>(msg->wParam) != WindowDialogs::presentationWindow(m_peer)->winId())
            return false;
        *result = MA_NOACTIVATEANDEAT;
        presentDialog();
        return true;
    }
#endif
    QPointer<QWidget> m_peer;
    Dialog *m_dialog;
};

DialogButtonBar::DialogButtonBar(QWidget *parent) : QWidget(parent) {
    setObjectName("DialogButtonBar");
    setAttribute(Qt::WA_StyledBackground);

    m_mainLayout = new QHBoxLayout;
    m_mainLayout->setSpacing(12);
    m_mainLayout->setContentsMargins({12, 12, 12, 12});
    m_buttonBox = new PlatformDialogButtonBox(this);
    m_buttonBox->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_buttonBox->setAttribute(Qt::WA_NoSystemBackground);
    m_mainLayout->addWidget(m_buttonBox);

    setLayout(m_mainLayout);
    setContentsMargins({});
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    registerScreenControls();
    m_surface = new QQuickWidget(this);
    m_surface->setFocusPolicy(Qt::NoFocus);
    m_surface->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_surface->setSource(QUrl(QStringLiteral("qrc:/ui/DialogFooter.qml")));
    if (!m_surface->rootObject())
        qFatal("The dialog footer could not be loaded");
    auto *root = m_surface->rootObject();
    const auto updateInput = [view = m_surface, root] {
        root->setProperty("widgetHandlesKeys", root->window() == view->quickWindow());
    };
    connect(root, &QQuickItem::windowChanged, m_surface, updateInput);
    updateInput();
    m_footer = new DialogFooterItem(*m_buttonBox, *m_surface->rootObject());
    m_footer->setBackdrop(observeQuickWidgetBackground(
        *m_surface, *m_footer, [this](QPointF origin) { m_footer->setWindowOrigin(origin); }));
    const auto updateToolTip = [this] {
        QVariantMap colors;
        for (const auto *token : {"tooltip.text", "tooltip.background", "tooltip.border"}) {
            const auto name = QString::fromLatin1(token);
            colors.insert(name, ThemeManager::instance()->semanticColor(name));
        }
        m_surface->rootObject()->setProperty("tipColors", colors);
    };
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, updateToolTip);
    updateToolTip();
}

DialogButtonBar::~DialogButtonBar() {
    delete m_surface;
    delete m_mainLayout;
}

void DialogButtonBar::addButton(Button *button, QDialogButtonBox::ButtonRole role) {
    if (!button)
        return;
    m_buttonBox->addButton(button, role);
    m_footer->addButton(*button);
}

QQuickItem *DialogButtonBar::contentItem() const {
    return m_surface->rootObject();
}

QQuickItem *DialogButtonBar::control(const Button &button) const {
    return m_footer->control(button);
}

void DialogButtonBar::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    m_surface->setGeometry(rect());
}

void DialogButtonBar::reset() {
    // clear() deletes the buttons. They are retained by Dialog and reinserted.
    for (auto *button : m_buttonBox->buttons()) {
        if (auto *command = qobject_cast<Button *>(button))
            m_footer->removeButton(*command);
        m_buttonBox->removeButton(button);
        button->setParent(this);
        button->hide();
    }
}

QDialogButtonBox *DialogButtonBar::buttonBox() const {
    return m_buttonBox;
}

Dialog::Dialog(QWidget *parent, const Qt::WindowFlags f)
    : QDialog(parent ? parent : globalParent(), f) {
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    m_body = new QWidget;
    m_body->setContentsMargins(12, 12, 12, 0);

    m_mainLayout = new QVBoxLayout;
    m_mainLayout->addWidget(m_body);
    m_mainLayout->setContentsMargins(0, 0, 0, 0);
    m_mainLayout->setSpacing(0);
    setContentsMargins(0, 0, 0, 0);
    setLayout(m_mainLayout);
    setMinimumWidth(320);
    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);

    const auto useNativeFrame = appOptions->appearance()->effectiveUseNativeFrame();
    if (!useNativeFrame) {
#ifdef Q_OS_MAC
        // Match the main window before the agent creates the native window.
        // Cocoa reports the title bar as a safe area even after expanding the
        // client view; QWidget must not reserve that row above our title bar.
        setWindowFlag(Qt::ExpandedClientAreaHint, true);
        setWindowFlag(Qt::NoTitleBarBackgroundHint, true);
        setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
        // macOS keeps its traffic lights, so the title bar only has to give them
        // a slot; drawing a Windows-style close button next to them duplicated
        // what the platform already does.
        constexpr bool trafficLightArea = true;
#else
        constexpr bool trafficLightArea = false;
#endif
        m_dialogTitleBar = new DialogTitleBar(this, trafficLightArea);
        m_mainLayout->insertWidget(0, m_dialogTitleBar);

        m_agent = new QWK::WidgetWindowAgent(this);
        m_agent->setup(this);
        m_agent->setTitleBar(m_dialogTitleBar);
#ifdef Q_OS_MAC
        m_agent->setSystemButtonArea(m_dialogTitleBar->trafficLightArea());
        // Same early merge as the main window: setup() already created the native
        // window, and the mask has to be in place before the content is laid out.
        WindowFrameUtils::mergeTitleBarIntoContent(this);
#else
        m_agent->setSystemButton(QWK::WindowAgentBase::Close, m_dialogTitleBar->closeButton());
        connect(m_dialogTitleBar, &DialogTitleBar::closeTriggered, this, &QDialog::reject);
#endif
    }

    auto *theme = ThemeManager::instance();
    theme->addWindow(this);
    connect(theme, &ThemeManager::themeChanged, this, &Dialog::dialogColorsChanged);
}

Dialog::~Dialog() {
    m_blockedPeers.clear();
    ThemeManager::instance()->removeWindow(this);
    // Let QWidget tear down the button bar after QDialog clears focus. Deleting
    // it here can send an auto-default button's focus event into a partially
    // destroyed child tree.
}

int Dialog::exec() {
    const WindowDialogs::DialogExecution execution(this);
    return QDialog::exec();
}

void Dialog::showEvent(QShowEvent *event) {
    auto *owner = WindowDialogs::presentationWindow(parentWidget());
    if (event->spontaneous() || testAttribute(Qt::WA_Moved) ||
        windowModality() != Qt::ApplicationModal || !owner || !owner->isVisible() ||
        owner == parentWidget()->window()->windowHandle()) {
        QDialog::showEvent(event);
        return;
    }

    // QDialog's automatic placement uses the widget parent. The visible document owns the frame.
    QRect frame = frameGeometry();
    frame.moveCenter(owner->geometry().center());
    if (auto *screen = owner->screen()) {
        const QRect area = screen->availableGeometry();
        frame.moveLeft(qMax(area.left(), qMin(frame.left(), area.right() - frame.width() + 1)));
        frame.moveTop(qMax(area.top(), qMin(frame.top(), area.bottom() - frame.height() + 1)));
    }
    move(frame.topLeft());
    QDialog::showEvent(event);
    setAttribute(Qt::WA_Moved, false);
}

bool Dialog::event(QEvent *event) {
    if (m_projectModal && event->type() == QEvent::Show && parentWidget()) {
        auto *owner = parentWidget()->window();
        const auto project = owner->property("dsProjectWindow");
        if (project.isValid()) {
            for (auto *peer : QApplication::topLevelWidgets()) {
                if (peer != owner && peer->property("dsProjectWindow") == project &&
                    peer->isEnabled()) {
                    m_blockedPeers.push_back(std::make_unique<BlockedPeer>(peer, this));
                }
            }
        }
    } else if (event->type() == QEvent::Hide) {
        m_blockedPeers.clear();
    }
    // Keep the right-edge workaround filter attached to the platform window,
    // re-installing it whenever the native window is recreated (e.g. by
    // setWindowFlag calls).
    if (event->type() == QEvent::WinIdChange) {
        if (auto *window = windowHandle())
            window->installEventFilter(this);
    } else if (event->type() == QEvent::Show && m_dialogTitleBar) {
        // Same reclaim as the main window. Show alone is too early: the NSView
        // has no NSWindow yet at that point, so repeat it once the window is up.
        QTimer::singleShot(0, this, [this] { WindowFrameUtils::mergeTitleBarIntoContent(this); });
    } else if (event->type() == QEvent::WindowActivate && m_dialogTitleBar) {
        WindowFrameUtils::mergeTitleBarIntoContent(this);
    }
    return QDialog::event(event);
}

bool Dialog::eventFilter(QObject *watched, QEvent *event) {
    if (m_dialogTitleBar && watched == windowHandle()) {
        switch (event->type()) {
            case QEvent::MouseMove:
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick: {
                const auto *mouseEvent = static_cast<QMouseEvent *>(event);
                const QPointF pos = mouseEvent->position();
                // Same right-edge gap workaround as MainWindow::eventFilter; see
                // docs/design/title-bar-edge-deadzone-fix-design.md.
                if (pos.x() >= width() - 1.0 && m_dialogTitleBar->systemButtonAt(pos)) {
                    const QPointF fixedPos(width() - 1.5, pos.y());
                    QMouseEvent fixed(mouseEvent->type(), fixedPos, fixedPos,
                                      mouseEvent->globalPosition(), mouseEvent->button(),
                                      mouseEvent->buttons(), mouseEvent->modifiers(),
                                      mouseEvent->source(), mouseEvent->pointingDevice());
                    fixed.setTimestamp(mouseEvent->timestamp());
                    QCoreApplication::sendEvent(watched, &fixed);
                    return true;
                }
                break;
            }
            default:
                break;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void Dialog::setTitle(const QString &title) const {
    header()->setTitle(title);
}

void Dialog::setMessage(const QString &msg) const {
    header()->setMessage(msg);
}

QString Dialog::message() const {
    return m_header ? m_header->message() : QString();
}

DialogHeader *Dialog::header() const {
    if (!m_header) {
        auto *dialog = const_cast<Dialog *>(this);
        dialog->m_header = new DialogHeader(dialog);
        m_mainLayout->insertWidget(m_mainLayout->indexOf(m_body), m_header);
    }
    return m_header;
}

void Dialog::setPositiveButton(Button *button, QDialogButtonBox::ButtonRole role) {
    m_positiveButton = button;
    m_positiveRole = role;
    setButton();
}

void Dialog::setNegativeButton(Button *button, QDialogButtonBox::ButtonRole role) {
    m_negativeButton = button;
    m_negativeRole = role;
    setButton();
}

void Dialog::setNeutralButton(Button *button, QDialogButtonBox::ButtonRole role) {
    m_neutralButton = button;
    m_neutralRole = role;
    setButton();
}

QWidget *Dialog::body() const {
    return m_body;
}

QQuickWidget *Dialog::createBodyView() {
    auto *view = new QQuickWidget(body());
    view->setFocusPolicy(Qt::StrongFocus);
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    const auto refresh = [view] {
        view->setClearColor(ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
    };
    refresh();
    connect(this, &Dialog::dialogColorsChanged, view, refresh);
    return view;
}

QVariantMap Dialog::dialogColors() const {
    QVariantMap result;
    const auto *theme = ThemeManager::instance();
    for (const auto key : {"control.fill.default", "control.fill.hover", "control.fill.pressed",
                           "control.fill.disabled", "control.fill.checked", "control.fill.checkedHover",
                           "control.fill.checkedPressed", "control.fill.checkedDisabled",
                           "control.foreground.default", "control.foreground.disabled",
                           "control.foreground.pressed",
                           "control.border.default", "control.border.disabled", "control.border.focus",
                           "checkBox.fill.unchecked", "checkBox.fill.uncheckedHover",
                           "checkBox.fill.uncheckedPressed", "border.strong", "selection.inactiveFill",
                           "selection.textFill", "selection.text", "surface.input", "surface.popup",
                           "surface.window", "surface.panel", "text.primary", "text.secondary", "text.accent",
                           "scrollbar.handle", "scrollbar.handleHover", "accent.default"})
        result.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
    return result;
}

DialogButtonBar *Dialog::buttonBar() const {
    if (!m_buttonBar)
        const_cast<Dialog *>(this)->createButtonBar();
    return m_buttonBar;
}

QWidget *Dialog::globalParent() {
    const auto context = SingletonRegistry::current();
    for (auto *window : QApplication::topLevelWidgets()) {
        if (window->property("dsMainWindow").toBool() && ObjectContext::of(window) == context)
            return window;
    }
    return m_globalParent;
}

void Dialog::setProjectModal(bool enabled) {
    m_projectModal = enabled;
    setWindowModality(enabled ? Qt::WindowModal : Qt::NonModal);
}

QWK::WidgetWindowAgent *Dialog::windowAgent() const {
    return m_agent;
}

void Dialog::setGlobalContext(QWidget *parent) {
    m_globalParent = parent;
}

void Dialog::createButtonBar() {
    m_buttonBar = new DialogButtonBar(this);
    // The 12px gap above the button bar only applies when buttons exist;
    // button-less dialogs (e.g. the options dialog) get no dead space at the
    // bottom.
    m_mainLayout->addSpacing(12);
    m_mainLayout->addWidget(m_buttonBar);
}

void Dialog::setButton() {
    if (!m_buttonBar)
        createButtonBar();
    m_buttonBar->reset();

    if (m_positiveButton) {
        m_buttonBar->addButton(m_positiveButton, m_positiveRole);
        m_positiveButton->show();
        m_positiveButton->setDefault(true);
    }

    if (m_negativeButton) {
        m_buttonBar->addButton(m_negativeButton, m_negativeRole);
        m_negativeButton->show();
    }

    if (m_neutralButton) {
        m_buttonBar->addButton(m_neutralButton, m_neutralRole);
        m_neutralButton->show();
    }
}
