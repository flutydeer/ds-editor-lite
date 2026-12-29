#include "WindowDialogs.h"

#include <QGuiApplication>
#include <QEvent>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#ifdef Q_OS_WIN
#  include <QAbstractNativeEventFilter>
#  include <qt_windows.h>
#endif
#include <lite/Support/ObjectContext.h>

namespace WindowDialogs {
    static thread_local QList<SingletonRegistry::Context> executingDialogs;

    namespace {
        Owner fallbackOwner;
        constexpr auto projectWindowKey = "dsProjectWindow";
        constexpr auto projectModalKey = "dsProjectModal";

        QWindow *projectWindow(const QWindow *window) {
            return window ? window->property(projectWindowKey).value<QPointer<QWindow>>().data()
                          : nullptr;
        }

        QPoint centeredFramePosition(const QWindow &owner, QSize size) {
            QRect frame({}, size);
            frame.moveCenter(owner.geometry().center());
            if (auto *screen = owner.screen()) {
                const QRect area = screen->availableGeometry();
                frame.moveLeft(qMax(area.left(), qMin(frame.left(), area.right() - size.width() + 1)));
                frame.moveTop(qMax(area.top(), qMin(frame.top(), area.bottom() - size.height() + 1)));
            }
            return frame.topLeft();
        }

        class InitialDialogPlacement final : public QObject {
        public:
            InitialDialogPlacement(QWindow &dialog, QWindow &owner)
                : QObject(&dialog), m_owner(&owner) {
                centerNativeFrame(dialog);
                dialog.installEventFilter(this);
            }

            bool eventFilter(QObject *watched, QEvent *event) override {
                auto *handle = static_cast<QWindow *>(watched);
                const bool exposed = event->type() == QEvent::Expose && handle->isExposed();
                if (exposed || event->type() == QEvent::Hide) {
                    handle->removeEventFilter(this);
                    if (exposed && m_owner) {
                        centerNativeFrame(*handle);
                        if (handle->modality() == Qt::ApplicationModal &&
                            QGuiApplication::platformName() == QStringLiteral("cocoa")) {
                            // AppKit restores the modal session's frame after delivering initial events.
                            QMetaObject::invokeMethod(this, [this, handle] {
                                if (m_owner && handle->isVisible())
                                    centerNativeFrame(*handle);
                                deleteLater();
                            }, Qt::QueuedConnection);
                            return false;
                        }
                    }
                    deleteLater();
                }
                return false;
            }

        private:
            void centerNativeFrame(QWindow &handle) const {
                const auto frame = handle.frameGeometry();
                const auto pos = centeredFramePosition(*m_owner, frame.size());
                if (frame.topLeft() != pos)
                    handle.setFramePosition(pos);
            }

            QPointer<QWindow> m_owner;
        };

    }

    void associateProjectWindow(QWindow &window, QWindow &mainWindow) {
        window.setProperty(projectWindowKey, QVariant::fromValue(QPointer<QWindow>(&mainWindow)));
    }

    Owner defaultOwner() {
        const auto context = SingletonRegistry::current();
        for (auto *window = QGuiApplication::focusWindow(); window; window = window->transientParent()) {
            if (projectWindow(window) && ObjectContext::of(window) == context)
                return window;
        }
        for (auto *window : QGuiApplication::topLevelWindows()) {
            if (projectWindow(window) == window && ObjectContext::of(window) == context)
                return window;
        }
        return fallbackOwner;
    }

    void setDefaultOwner(Owner owner) {
        fallbackOwner = owner;
    }

    void centerOnOwner(QWindow &dialog) {
        auto *owner = dialog.transientParent();
        if (!owner || !owner->isVisible())
            return;
        if (QGuiApplication::platformName() == QStringLiteral("cocoa") &&
            (dialog.modality() == Qt::WindowModal || dialog.type() == Qt::Sheet))
            return;
        new InitialDialogPlacement(dialog, *owner);
    }

    DialogActivity &DialogActivity::instance() {
        static thread_local DialogActivity activity;
        return activity;
    }

    qsizetype DialogActivity::depthFor(const SingletonRegistry::Context &context) {
        return executingDialogs.count(context);
    }

    DialogExecution::DialogExecution(const QObject *requester) {
        const auto owner = ObjectContext::of(requester);
        m_context = owner ? owner : SingletonRegistry::current();
        executingDialogs.append(m_context);
        auto &activity = DialogActivity::instance();
        emit activity.depthChanged(m_context, activity.depthFor(m_context));
    }

    DialogExecution::~DialogExecution() {
        executingDialogs.removeOne(m_context);
        auto &activity = DialogActivity::instance();
        emit activity.depthChanged(m_context, activity.depthFor(m_context));
    }

    bool DialogExecution::activeFor(const SingletonRegistry::Context &context) {
        return executingDialogs.contains(context);
    }

    static bool owns(const QWindow *owner, const QWindow *child) {
        return owner && child && (child == owner || owner->isAncestorOf(child));
    }

    static bool sharesOwner(const QWindow *window, const QWindow *dialog) {
        for (auto *parent = window; parent; parent = parent->parent(QWindow::IncludeTransients))
            if (owns(parent, dialog))
                return true;
        if (auto *project = projectWindow(window)) {
            for (auto *modal = dialog; modal; modal = modal->transientParent()) {
                auto *owner = modal->transientParent();
                if (modal->property(projectModalKey).toBool() && projectWindow(owner) == project)
                    return true;
            }
        }
        return false;
    }

    static QWindow *blockingWindowFor(const QWindow *owner) {
        auto *active = QGuiApplication::modalWindow();
        if (!active || owns(active, owner))
            return nullptr;
        QWindow *blocker = nullptr;
        for (auto *dialog : QGuiApplication::topLevelWindows()) {
            if (!dialog->isVisible() || dialog->modality() == Qt::NonModal || owns(dialog, owner))
                continue;
            if (dialog->modality() != Qt::ApplicationModal && !sharesOwner(owner, dialog))
                continue;
            if (owns(dialog, active))
                return active;
            if (!blocker || owns(blocker, dialog))
                blocker = dialog;
        }
        return blocker;
    }

    QWindow *blockingWindow(const QWindow &window) { return blockingWindowFor(&window); }

    // The other editor is an independent top-level window, outside Qt's window-modal hierarchy.
    class BlockedPeer final : public QObject
#ifdef Q_OS_WIN
        , public QAbstractNativeEventFilter
#endif
    {
    public:
        BlockedPeer(QWindow *peer, QWindow *dialog) : m_peer(peer), m_dialog(dialog) {
            peer->installEventFilter(this);
#ifdef Q_OS_WIN
            qApp->installNativeEventFilter(this);
#endif
        }

        ~BlockedPeer() override {
#ifdef Q_OS_WIN
            qApp->removeNativeEventFilter(this);
#endif
            if (m_peer)
                m_peer->removeEventFilter(this);
        }

    private:
        void presentDialog() const {
            auto *target = WindowDialogs::blockingWindow(*m_dialog);
            if (!target)
                target = m_dialog;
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
                case QEvent::KeyPress:
                case QEvent::KeyRelease:
                case QEvent::ShortcutOverride:
                case QEvent::Wheel:
                case QEvent::DragEnter:
                case QEvent::Drop:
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
                    if (watched == m_peer) {
                        QTimer::singleShot(0, this, [this] {
                            if (m_peer && QGuiApplication::focusWindow() == m_peer)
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
            if (msg->message != WM_MOUSEACTIVATE || static_cast<WId>(msg->wParam) != m_peer->winId())
                return false;
            *result = MA_NOACTIVATEANDEAT;
            presentDialog();
            return true;
        }
#endif
        QPointer<QWindow> m_peer;
        QWindow *m_dialog;
    };

    ProjectModalScope::ProjectModalScope(QWindow &dialog, const QObject *documentOwner) {
        if (documentOwner)
            m_execution.emplace(documentOwner);
        auto *owner = dialog.transientParent();
        if (auto *project = projectWindow(owner)) {
            dialog.setProperty(projectModalKey, true);
            for (auto *peer : QGuiApplication::topLevelWindows()) {
                if (peer != owner && projectWindow(peer) == project)
                    m_blockedPeers.push_back(std::make_unique<BlockedPeer>(peer, &dialog));
            }
        }
    }

    bool blocks(const QWindow &window) {
        return blockingWindowFor(&window);
    }

}
