#pragma once

#include <QAccessible>
#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QTest>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#include <functional>
#include <utility>

namespace TestSupport {
    // Answer after showEvent returns, including dialogs entered through a nested exec().
    template <class Dialog>
    class ModalDialogResponse final : public QObject {
    public:
        explicit ModalDialogResponse(std::function<void(Dialog &)> answer,
                                     std::function<bool(const Dialog &)> matches = {})
            : answer(std::move(answer)), matches(std::move(matches)) {
            qApp->installEventFilter(this);
        }

    private:
        bool eventFilter(QObject *watched, QEvent *event) override {
            if (event->type() != QEvent::Show || event->spontaneous())
                return false;
            auto *dialog = qobject_cast<Dialog *>(watched);
            if (dialog && dialog->isModal() && (!matches || matches(*dialog))) {
                // Cocoa can enter a modal loop from the event source that is delivering a
                // queued menu command. A nonzero timer has its own native run-loop source.
                QTimer::singleShot(1, Qt::PreciseTimer, this, [this, dialog = QPointer(dialog)] {
                    if (!dialog || !dialog->isVisible())
                        return;
                    answer(*dialog);
                    if (dialog && dialog->isVisible()) {
                        const auto title = dialog->windowTitle();
                        dialog->reject();
                        if (!QTest::currentTestFailed())
                            QFAIL(qPrintable(QStringLiteral("Modal dialog stayed open: %1").arg(title)));
                    }
                });
            }
            return false;
        }

        std::function<void(Dialog &)> answer;
        std::function<bool(const Dialog &)> matches;
    };

    inline void acceptFile(QFileDialog &picker, const QString &path) {
        auto *name = picker.findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
        QVERIFY(name);
        // selectFile leaves an actively edited name alone. Release it so the
        // selection and the name both refer to the requested save destination.
        name->clearFocus();
        picker.selectFile(path);
        const auto files = picker.selectedFiles();
        QCOMPARE(files.size(), 1);
        const QFileInfo selected(files.first());
        const QFileInfo expected(path);
        QCOMPARE(selected.fileName(), expected.fileName());
        QCOMPARE(selected.dir().canonicalPath(), expected.dir().canonicalPath());
        const ModalDialogResponse<QMessageBox> unexpectedPrompt([](QMessageBox &prompt) {
            QFAIL(qPrintable(prompt.text()));
        });
        static_cast<QDialog &>(picker).accept();
    }

    inline QAccessibleInterface *visibleControl(QAccessibleInterface *root, QAccessible::Role role) {
        if (!root || !root->isValid() || root->state().invisible)
            return nullptr;
        if (root->role() == role)
            return root;
        for (int index = 0; index < root->childCount(); ++index) {
            if (auto *control = visibleControl(root->child(index), role))
                return control;
        }
        return nullptr;
    }

    template <typename Dialog>
    Dialog *visibleDialogForWindow(const QWindow &owner) {
        for (auto *widget : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<Dialog *>(widget);
            if (dialog && dialog->isVisible() && dialog->windowHandle() &&
                dialog->windowHandle()->transientParent() == &owner)
                return dialog;
        }
        return nullptr;
    }
}
