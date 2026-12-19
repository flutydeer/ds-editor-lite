#pragma once
#include "QuickItems.h"

#include <QAbstractEventDispatcher>
#include <QAccessible>
#include <QApplication>
#include <QEvent>
#include <QClipboard>
#include <QDir>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QWindow>
#include <functional>
#include <type_traits>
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
                        const auto title = dialog->title();
                        dialog->close();
                        if (!QTest::currentTestFailed())
                            QFAIL(qPrintable(QStringLiteral("Modal dialog stayed open: %1").arg(title)));
                        return;
                    }
#ifdef Q_OS_MACOS
                    // QTest processes events after a click and can consume the native wakeup
                    // for the suspended Cocoa modal loop. Let it recheck its exit flag.
                    if (QThread::currentThread()->loopLevel() > 0)
                        QAbstractEventDispatcher::instance()->interrupt();
#endif
                });
            }
            return false;
        }

        std::function<void(Dialog &)> answer;
        std::function<bool(const Dialog &)> matches;
    };

    class FilePickerResponse {
    public:
        explicit FilePickerResponse(std::function<void(QQuickWindow &)> answer)
            : m_response([answer = std::move(answer)](QQuickWindow &window) {
                  QVERIFY(QTest::qWaitForWindowExposed(&window));
                  const QPointer<QQuickWindow> picker(&window);
                  answer(window);
                  if (!QTest::currentTestFailed() && picker && picker->isVisible())
                      QTRY_VERIFY(!picker || !picker->isVisible());
              }, [](const QQuickWindow &window) {
                  return window.objectName() == QStringLiteral("filePicker");
              }) {}
    private:
        ModalDialogResponse<QQuickWindow> m_response;
    };

    inline void clickPickerButton(QQuickWindow &picker, QString text) {
        text.remove(u'&');
        QQuickItem *button = nullptr;
        QTRY_VERIFY((button = findQuickItem(picker.contentItem(), [&](QQuickItem *item) {
            return item->isVisible() && item->isEnabled() && !item->size().isEmpty() &&
                   item->metaObject()->indexOfSignal("clicked()") >= 0 &&
                   item->property("text").toString().remove(u'&') == text;
        })));
        QTest::mouseClick(&picker, Qt::LeftButton, {}, quickCenter(button));
    }

    inline void enterFilePath(QQuickWindow &picker, const QString &path) {
        QVERIFY(QTest::qWaitForWindowFocused(&picker));
        QTest::keyClick(&picker, Qt::Key_L, Qt::ControlModifier);
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = picker.activeFocusItem()) &&
                    field->metaObject()->indexOfMethod("selectAll()") >= 0);
        const auto text = QDir::toNativeSeparators(path);
        QGuiApplication::clipboard()->setText(text);
        QTest::keySequence(&picker, QKeySequence::SelectAll);
        QTest::keySequence(&picker, QKeySequence::Paste);
        QCOMPARE(field->property("text").toString(), text);
        QTest::keyClick(&picker, Qt::Key_Return);
    }

    inline QAccessibleInterface *visibleControl(QAccessibleInterface *root, QAccessible::Role role,
                                                const QString &name = {}) {
        if (!root || !root->isValid() || root->state().invisible)
            return nullptr;
        if (root->role() == role && (name.isNull() || root->text(QAccessible::Name) == name))
            return root;
        for (int index = 0; index < root->childCount(); ++index) {
            if (auto *control = visibleControl(root->child(index), role, name))
                return control;
        }
        return nullptr;
    }

    inline bool clickDialogButton(QWindow &dialog, const QString &name) {
        QPoint point;
        const auto ready = [&] {
            if (!dialog.isExposed())
                return false;
            auto *root = QAccessible::queryAccessibleInterface(&dialog);
            auto *button = visibleControl(root, QAccessible::Button, name);
            if (!button || button->state().disabled || button->rect().isEmpty())
                return false;
            const auto center = button->rect().center();
            point = dialog.mapFromGlobal(center);
            if (!QRect(QPoint(), dialog.size()).contains(point))
                return false;
            // A newly shown button box can expose names before laying out its buttons.
            for (auto *hit = root->childAt(center.x(), center.y()); hit; ) {
                if (hit == button)
                    return true;
                auto *child = hit->childAt(center.x(), center.y());
                if (child == hit)
                    break;
                hit = child;
            }
            return false;
        };
        if (!QTest::qWaitFor(ready))
            return false;
        QTest::mouseClick(&dialog, Qt::LeftButton, Qt::NoModifier, point);
        return true;
    }

    template <typename Dialog>
    Dialog *visibleDialogForWindow(const QWindow &owner) {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            auto *dialog = qobject_cast<Dialog *>(window);
            if (dialog && dialog->isVisible() && dialog->transientParent() == &owner)
                return dialog;
        }
        return nullptr;
    }
}
