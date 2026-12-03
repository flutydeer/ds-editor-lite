#include "WindowDialogs.h"

#include <QApplication>
#include <QEvent>
#include <QPointer>
#include <QWindow>
#include <lite/Support/ObjectContext.h>

namespace WindowDialogs {
    static thread_local QList<SingletonRegistry::Context> executingDialogs;

    namespace {
        constexpr auto presentationProperty = "dsPresentationWindow";

        void bindOwner(QWidget *dialog) {
            auto *parent = dialog->parentWidget();
            if (!parent || !dialog->isWindow())
                return;
            auto *controls = parent->window();
            auto *owner = controls->property(presentationProperty).value<QWindow *>();
            if (owner) {
                // QDialog maps its widget parent's client rectangle to the screen. Hidden
                // widgets cache geometry changes without moving their native window.
                controls->setScreen(owner->screen());
                controls->setGeometry(owner->geometry());
                dialog->winId();
                if (auto *handle = controls->windowHandle())
                    handle->setGeometry(owner->geometry());
                if (auto *handle = dialog->windowHandle(); handle && handle->transientParent() != owner)
                    handle->setTransientParent(owner);
            }
        }

        class DialogOwnerFilter final : public QObject {
        public:
            using QObject::QObject;
            bool eventFilter(QObject *watched, QEvent *event) override {
                if (event->type() == QEvent::Show && watched->isWidgetType())
                    bindOwner(static_cast<QWidget *>(watched));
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
        auto *root = widget->window();
        if (auto *window = root->property(presentationProperty).value<QWindow *>())
            return window;
        return root->windowHandle();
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

    static QStringList choose(QWidget *parent, const QString &caption, const QString &dir,
                              const QString &filter, QFileDialog::FileMode mode,
                              QFileDialog::AcceptMode accept, QString *selectedFilter = nullptr,
                              Qt::WindowModality modality = Qt::WindowModal) {
        QFileDialog dialog(parent, caption, dir, filter);
        dialog.setFileMode(mode);
        dialog.setAcceptMode(accept);
        if (mode == QFileDialog::Directory)
            dialog.setOption(QFileDialog::ShowDirsOnly);
        if (selectedFilter)
            dialog.selectNameFilter(*selectedFilter);
        dialog.setWindowModality(modality);
        if (exec(dialog) != QDialog::Accepted)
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
        QInputDialog dialog(parent);
        dialog.setWindowTitle(title);
        dialog.setLabelText(label);
        dialog.setTextEchoMode(mode);
        dialog.setTextValue(text);
        dialog.setWindowModality(Qt::WindowModal);
        const bool accepted = exec(dialog) == QDialog::Accepted;
        if (ok)
            *ok = accepted;
        return accepted ? dialog.textValue() : QString();
    }

    static QMessageBox::StandardButton
        message(QWidget *parent, QMessageBox::Icon icon, const QString &title, const QString &text,
                QMessageBox::StandardButtons buttons,
                QMessageBox::StandardButton defaultButton = QMessageBox::NoButton) {
        QMessageBox dialog(icon, title, text, buttons, parent);
        dialog.setDefaultButton(defaultButton);
        dialog.setWindowModality(Qt::WindowModal);
        exec(dialog);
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
