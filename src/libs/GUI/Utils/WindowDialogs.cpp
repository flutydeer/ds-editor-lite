#include "WindowDialogs.h"

#include <QApplication>
#include <QEvent>
#include <QPointer>
#include <QScreen>
#include <QWindow>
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

        QWindow *documentSurface(const QWidget *widget) {
            return widget ? widget->window()->property(presentationProperty).value<QWindow *>()
                          : nullptr;
        }

        QWindow *bindOwner(QWidget *dialog) {
            if (!dialog->isWindow())
                return nullptr;
            auto *owner = documentSurface(dialog->parentWidget());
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
                auto *widget = static_cast<QWidget *>(watched);
                if (!widget->isWindow())
                    return false;
                const bool positioned = widget->testAttribute(Qt::WA_Moved);
                auto *owner = bindOwner(widget);
                auto *dialog = qobject_cast<QDialog *>(widget);
                if (owner && owner->isVisible() && dialog && !positioned &&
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

    void setPresentationWindow(QWidget &controls, QWindow &window) {
        controls.setProperty(presentationProperty, QVariant::fromValue(&window));
        static QPointer<DialogOwnerFilter> filter;
        if (!filter) {
            filter = new DialogOwnerFilter(qApp);
            qApp->installEventFilter(filter);
        }
    }

    QWindow *presentationWindow(const QWidget *widget) {
        if (!widget)
            return nullptr;
        if (auto *window = documentSurface(widget))
            return window;
        return widget->window()->windowHandle();
    }

    void centerOnOwner(QDialog &dialog) {
        auto *owner = documentSurface(dialog.parentWidget());
        if (!owner || !owner->isVisible())
            return;
        dialog.setScreen(owner->screen());
        dialog.ensurePolished();
        dialog.adjustSize();
        bindOwner(&dialog);
        new InitialDialogPlacement(dialog, *owner);
    }

    DialogExecution::DialogExecution(const QWidget *dialog) {
        const auto owner = ObjectContext::of(dialog);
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

    bool blocks(const QWidget *window) {
        return !window || !window->isEnabled() || blockingWindow(window);
    }

    bool blocks(const QWindow &window) {
        return blockingWindowFor(&window);
    }

    int exec(QDialog &dialog) {
        bindOwner(&dialog);
        const DialogExecution execution(&dialog);
        return dialog.exec();
    }

    static int execPlatformDialog(QDialog &dialog, QWidget *requester, QWindow *owner) {
        if (owner) {
            // Qt's native dialog helper prefers nativeParentWidget() to the transient window.
            // A dialog requested by a Quick document therefore has only a QWindow owner.
            const auto context = ObjectContext::of(requester);
            const SingletonRegistry::Scope scope(context ? context : SingletonRegistry::current());
            ObjectContext::bind(&dialog);
            dialog.setScreen(owner->screen());
            dialog.winId();
            dialog.windowHandle()->setTransientParent(owner);
            QObject::connect(owner, &QObject::destroyed, &dialog, &QDialog::reject);
        }
        return exec(dialog);
    }

    static QStringList choose(QWidget *parent, const QString &caption, const QString &dir,
                              const QString &filter, QFileDialog::FileMode mode,
                              QFileDialog::AcceptMode accept, QString *selectedFilter = nullptr,
                              Qt::WindowModality modality = Qt::WindowModal) {
        auto *owner = documentSurface(parent);
        QFileDialog dialog(owner ? nullptr : parent, caption, dir, filter);
        dialog.setFileMode(mode);
        dialog.setAcceptMode(accept);
        if (mode == QFileDialog::Directory)
            dialog.setOption(QFileDialog::ShowDirsOnly);
        if (selectedFilter)
            dialog.selectNameFilter(*selectedFilter);
        dialog.setWindowModality(modality);
        if (execPlatformDialog(dialog, parent, owner) != QDialog::Accepted)
            return {};
        if (selectedFilter)
            *selectedFilter = dialog.selectedNameFilter();
        return dialog.selectedFiles();
    }

    QString getOpenFileName(QWidget *parent, const QString &caption, const QString &dir,
                            const QString &filter) {
        return choose(parent, caption, dir, filter, QFileDialog::ExistingFile,
                      QFileDialog::AcceptOpen)
            .value(0);
    }

    QStringList getOpenFileNames(QWidget *parent, const QString &caption, const QString &dir,
                                 const QString &filter) {
        return choose(parent, caption, dir, filter, QFileDialog::ExistingFiles,
                      QFileDialog::AcceptOpen, nullptr,
                      parent ? Qt::WindowModal : Qt::ApplicationModal);
    }

    QString getSaveFileName(QWidget *parent, const QString &caption, const QString &dir,
                            const QString &filter, QString *selectedFilter,
                            Qt::WindowModality modality) {
        return choose(parent, caption, dir, filter, QFileDialog::AnyFile, QFileDialog::AcceptSave,
                      selectedFilter, modality)
            .value(0);
    }

    QString getExistingDirectory(QWidget *parent, const QString &caption, const QString &dir) {
        return choose(parent, caption, dir, {}, QFileDialog::Directory, QFileDialog::AcceptOpen)
            .value(0);
    }

    QString getText(QWidget *parent, const QString &title, const QString &label,
                    QLineEdit::EchoMode mode, const QString &text, bool *ok) {
        auto *owner = documentSurface(parent);
        QInputDialog dialog(owner ? nullptr : parent);
        dialog.setWindowTitle(title);
        dialog.setLabelText(label);
        dialog.setTextEchoMode(mode);
        dialog.setTextValue(text);
        dialog.setWindowModality(Qt::WindowModal);
        const bool accepted = execPlatformDialog(dialog, parent, owner) == QDialog::Accepted;
        if (ok)
            *ok = accepted;
        return accepted ? dialog.textValue() : QString();
    }

    static QMessageBox::StandardButton
        message(QWidget *parent, QMessageBox::Icon icon, const QString &title, const QString &text,
                QMessageBox::StandardButtons buttons,
                QMessageBox::StandardButton defaultButton = QMessageBox::NoButton) {
        auto *owner = documentSurface(parent);
        QMessageBox dialog(icon, title, text, buttons, owner ? nullptr : parent);
        dialog.setDefaultButton(defaultButton);
        dialog.setWindowModality(Qt::WindowModal);
        execPlatformDialog(dialog, parent, owner);
        return dialog.standardButton(dialog.clickedButton());
    }

    QMessageBox::StandardButton question(QWidget *parent, const QString &title, const QString &text,
                                         QMessageBox::StandardButtons buttons,
                                         QMessageBox::StandardButton defaultButton) {
        return message(parent, QMessageBox::Question, title, text, buttons, defaultButton);
    }

    void warning(QWidget *parent, const QString &title, const QString &text) {
        message(parent, QMessageBox::Warning, title, text, QMessageBox::Ok);
    }

    void critical(QWidget *parent, const QString &title, const QString &text) {
        message(parent, QMessageBox::Critical, title, text, QMessageBox::Ok);
    }

    void information(QWidget *parent, const QString &title, const QString &text) {
        message(parent, QMessageBox::Information, title, text, QMessageBox::Ok);
    }
}
