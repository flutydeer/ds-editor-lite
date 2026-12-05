#include "WindowDialogs.h"

#include <QApplication>
#include <QEvent>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#ifdef Q_OS_WIN
#  include <QAbstractNativeEventFilter>
#  include <qt_windows.h>
#endif
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>

namespace WindowDialogs {
    Owner::Owner(QWidget *widget) : m_object(widget) {}
    Owner::Owner(QWindow *window) : m_object(window) {}
    QWidget *Owner::widget() const { return qobject_cast<QWidget *>(object()); }
    QWindow *Owner::window() const {
        if (auto *control = widget())
            return control->window()->windowHandle();
        return qobject_cast<QWindow *>(object());
    }

    static thread_local QList<SingletonRegistry::Context> executingDialogs;

    namespace {
        constexpr auto presentationProperty = "dsPresentationWindow";
        Owner fallbackOwner;

        void registerDialogStyleRoot(QDialog &dialog) {
            // A transient QWindow owner does not provide a QWidget stylesheet ancestor.
            if (!dialog.parentWidget())
                ThemeManager::instance()->addStyleRoot(&dialog);
        }

        QWindow *bindOwner(QDialog *dialog) {
            auto *owner = dialog->property(presentationProperty).value<QPointer<QWindow>>().data();
            if (owner) {
                if (!dialog->testAttribute(Qt::WA_Moved) && dialog->screen() != owner->screen())
                    dialog->setScreen(owner->screen());
                dialog->winId();
                if (auto *handle = dialog->windowHandle(); handle && handle->transientParent() != owner)
                    handle->setTransientParent(owner);
            }
            return owner;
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
            InitialDialogPlacement(QDialog &dialog, QWindow &owner)
                : QObject(dialog.windowHandle()), m_owner(&owner) {
                auto *handle = dialog.windowHandle();
                const auto margins = handle->frameMargins();
                const auto frameSize = QRect({}, dialog.size()).marginsAdded(margins).size();
                const auto origin = centeredFramePosition(owner, frameSize);
                // The widget and the platform window can acquire their first geometry separately.
                dialog.move(origin);
                handle->setGeometry(QRect(origin, frameSize).marginsRemoved(margins));
                handle->installEventFilter(this);
            }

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

        class DialogOwnerFilter final : public QObject {
        public:
            using QObject::QObject;
            bool eventFilter(QObject *watched, QEvent *event) override {
                if (event->type() != QEvent::Show || event->spontaneous() ||
                    !watched->isWidgetType())
                    return false;
                auto *dialog = qobject_cast<QDialog *>(watched);
                if (!dialog)
                    return false;
                const bool positioned = dialog->testAttribute(Qt::WA_Moved);
                auto *owner = bindOwner(dialog);
                if (owner && owner->isVisible() && !positioned &&
                    !dialog->testAttribute(Qt::WA_DontShowOnScreen)) {
                    const bool sheet = QGuiApplication::platformName() == QStringLiteral("cocoa") &&
                                       (dialog->windowModality() == Qt::WindowModal ||
                                        dialog->windowType() == Qt::Sheet);
                    if (!sheet)
                        new InitialDialogPlacement(*dialog, *owner);
                }
                return false;
            }
        };
    }

    Owner defaultOwner() {
        const auto context = SingletonRegistry::current();
        for (auto *window = QGuiApplication::focusWindow(); window; window = window->transientParent()) {
            if (window->property("dsProjectWindow").isValid() && ObjectContext::of(window) == context)
                return window;
        }
        for (auto *window : QGuiApplication::topLevelWindows()) {
            if (window->property("dsMainWindow").toBool() && ObjectContext::of(window) == context)
                return window;
        }
        return fallbackOwner;
    }

    void setDefaultOwner(Owner owner) {
        fallbackOwner = owner;
    }

    void setOwner(QDialog &dialog, Owner requester) {
        if (auto *widget = requester.widget()) {
            if (dialog.parentWidget() != widget)
                dialog.setParent(widget, dialog.windowFlags());
            return;
        }
        auto *window = requester.window();
        if (!window) {
            registerDialogStyleRoot(dialog);
            return;
        }
        const auto context = ObjectContext::of(window);
        const SingletonRegistry::Scope scope(context ? context : SingletonRegistry::current());
        ObjectContext::bind(&dialog);
        if (dialog.parentWidget())
            dialog.setParent(nullptr, dialog.windowFlags());
        registerDialogStyleRoot(dialog);
        if (dialog.property(presentationProperty).value<QPointer<QWindow>>() == window)
            return;
        dialog.setProperty(presentationProperty, QVariant::fromValue(QPointer<QWindow>(window)));
        bindOwner(&dialog);
        QObject::connect(window, &QObject::destroyed, &dialog, [&dialog] {
            if (dialog.property(presentationProperty).value<QPointer<QWindow>>().isNull())
                dialog.reject();
        });
        static QPointer<DialogOwnerFilter> filter;
        if (!filter)
            filter = new DialogOwnerFilter(qApp);
        dialog.installEventFilter(filter);
    }

    QWindow *presentationWindow(const QWidget *widget) {
        if (!widget)
            return nullptr;
        return widget->window()->windowHandle();
    }

    void centerOnOwner(QDialog &dialog) {
        auto *owner = bindOwner(&dialog);
        if (!owner || !owner->isVisible())
            return;
        dialog.setScreen(owner->screen());
        dialog.ensurePolished();
        dialog.adjustSize();
        new InitialDialogPlacement(dialog, *owner);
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

    DialogExecution::DialogExecution(const QObject *requester) {
        const auto owner = ObjectContext::of(requester);
        m_context = owner ? owner : SingletonRegistry::current();
        executingDialogs.append(m_context);
    }

    DialogExecution::~DialogExecution() {
        executingDialogs.removeOne(m_context);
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
        const auto project = window->property("dsProjectWindow");
        if (project.isValid()) {
            for (auto *modal = dialog; modal; modal = modal->transientParent()) {
                auto *owner = modal->transientParent();
                if (modal->property("dsProjectModal").toBool() && owner &&
                    owner->property("dsProjectWindow") == project)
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

    QWindow *blockingWindow(const QWidget *window) {
        return blockingWindowFor(presentationWindow(window));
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

    std::vector<std::unique_ptr<QObject>> blockProjectPeers(QWindow &dialog) {
        std::vector<std::unique_ptr<QObject>> peers;
        auto *owner = dialog.transientParent();
        const auto project = owner ? owner->property("dsProjectWindow") : QVariant{};
        if (project.isValid()) {
            dialog.setProperty("dsProjectModal", true);
            for (auto *peer : QGuiApplication::topLevelWindows()) {
                if (peer != owner && peer->property("dsProjectWindow") == project)
                    peers.push_back(std::make_unique<BlockedPeer>(peer, &dialog));
            }
        }
        return peers;
    }

    bool blocks(const QWidget *window) {
        return !window || !window->isEnabled() || blockingWindow(window);
    }

    bool blocks(const QWindow &window) {
        return blockingWindowFor(&window);
    }

    int exec(QDialog &dialog) {
        registerDialogStyleRoot(dialog);
        bindOwner(&dialog);
        const DialogExecution execution(&dialog);
        return dialog.exec();
    }

    static int execPlatformDialog(QDialog &dialog, Owner requester) {
        setOwner(dialog, requester);
        return exec(dialog);
    }

    static QStringList choose(Owner parent, const QString &caption, const QString &dir,
                              const QString &filter, QFileDialog::FileMode mode,
                              QFileDialog::AcceptMode accept, QString *selectedFilter = nullptr,
                              Qt::WindowModality modality = Qt::WindowModal) {
        QFileDialog dialog(parent.widget(), caption, dir, filter);
        dialog.setFileMode(mode);
        dialog.setAcceptMode(accept);
        if (mode == QFileDialog::Directory)
            dialog.setOption(QFileDialog::ShowDirsOnly);
        if (selectedFilter)
            dialog.selectNameFilter(*selectedFilter);
        dialog.setWindowModality(modality);
        if (execPlatformDialog(dialog, parent) != QDialog::Accepted)
            return {};
        if (selectedFilter)
            *selectedFilter = dialog.selectedNameFilter();
        return dialog.selectedFiles();
    }

    QString getOpenFileName(Owner parent, const QString &caption, const QString &dir,
                            const QString &filter) {
        return choose(parent, caption, dir, filter, QFileDialog::ExistingFile,
                      QFileDialog::AcceptOpen)
            .value(0);
    }

    QStringList getOpenFileNames(Owner parent, const QString &caption, const QString &dir,
                                 const QString &filter) {
        return choose(parent, caption, dir, filter, QFileDialog::ExistingFiles,
                      QFileDialog::AcceptOpen, nullptr,
                      parent ? Qt::WindowModal : Qt::ApplicationModal);
    }

    QString getSaveFileName(Owner parent, const QString &caption, const QString &dir,
                            const QString &filter, QString *selectedFilter,
                            Qt::WindowModality modality) {
        return choose(parent, caption, dir, filter, QFileDialog::AnyFile, QFileDialog::AcceptSave,
                      selectedFilter, modality)
            .value(0);
    }

    QString getExistingDirectory(Owner parent, const QString &caption, const QString &dir) {
        return choose(parent, caption, dir, {}, QFileDialog::Directory, QFileDialog::AcceptOpen)
            .value(0);
    }

    QString getText(Owner parent, const QString &title, const QString &label,
                    QLineEdit::EchoMode mode, const QString &text, bool *ok) {
        QInputDialog dialog(parent.widget());
        dialog.setWindowTitle(title);
        dialog.setLabelText(label);
        dialog.setTextEchoMode(mode);
        dialog.setTextValue(text);
        dialog.setWindowModality(Qt::WindowModal);
        const bool accepted = execPlatformDialog(dialog, parent) == QDialog::Accepted;
        if (ok)
            *ok = accepted;
        return accepted ? dialog.textValue() : QString();
    }

    static QMessageBox::StandardButton
        message(Owner parent, QMessageBox::Icon icon, const QString &title, const QString &text,
                QMessageBox::StandardButtons buttons,
                QMessageBox::StandardButton defaultButton = QMessageBox::NoButton) {
        QMessageBox dialog(icon, title, text, buttons, parent.widget());
        dialog.setDefaultButton(defaultButton);
        dialog.setWindowModality(Qt::WindowModal);
        execPlatformDialog(dialog, parent);
        return dialog.standardButton(dialog.clickedButton());
    }

    QMessageBox::StandardButton question(Owner parent, const QString &title, const QString &text,
                                         QMessageBox::StandardButtons buttons,
                                         QMessageBox::StandardButton defaultButton) {
        return message(parent, QMessageBox::Question, title, text, buttons, defaultButton);
    }

    void warning(Owner parent, const QString &title, const QString &text) {
        message(parent, QMessageBox::Warning, title, text, QMessageBox::Ok);
    }

    void critical(Owner parent, const QString &title, const QString &text) {
        message(parent, QMessageBox::Critical, title, text, QMessageBox::Ok);
    }

    void information(Owner parent, const QString &title, const QString &text) {
        message(parent, QMessageBox::Information, title, text, QMessageBox::Ok);
    }
}
