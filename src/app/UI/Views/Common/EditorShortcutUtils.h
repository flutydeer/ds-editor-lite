#ifndef EDITORSHORTCUTUTILS_H
#define EDITORSHORTCUTUTILS_H

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QShortcut>
#include <QTextEdit>
#include <QVariant>
#include <QWidget>
#include <lite/GUI/Utils/WindowDialogs.h>

#include <functional>
#include <utility>

namespace EditorShortcutUtils {

    // Top-level editor windows mark themselves with this property. Shortcuts
    // owned by the primary window stay application-wide, so every editor window
    // must be recognized here instead of hard-coding class names.
    inline constexpr const char kEditorWindowProperty[] = "dsEditorWindow";

    inline bool isEditorWindow(const QWidget *window) {
        return window && window->property(kEditorWindowProperty).toBool();
    }

    inline bool isTextInput(const QWidget *widget) {
        auto *input = qobject_cast<QQuickItem *>(QGuiApplication::focusObject());
        if (!input) {
            if (auto *window = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow()))
                input = window->activeFocusItem();
            else if (const auto *quick = qobject_cast<const QQuickWidget *>(widget))
                input = quick->quickWindow()->activeFocusItem();
        }
        return (input && input->flags().testFlag(QQuickItem::ItemAcceptsInputMethod)) ||
               qobject_cast<const QLineEdit *>(widget) || qobject_cast<const QTextEdit *>(widget) ||
               qobject_cast<const QPlainTextEdit *>(widget) ||
               qobject_cast<const QAbstractSpinBox *>(widget);
    }

    inline void guardTextInput(QShortcut *shortcut) {
        const auto refresh = [shortcut] {
            shortcut->setEnabled(!isTextInput(QApplication::focusWidget()));
        };
        QObject::connect(qApp, &QGuiApplication::focusObjectChanged, shortcut, refresh);
        QObject::connect(qApp, &QApplication::focusChanged, shortcut, refresh);
        refresh();
    }

    namespace Detail {

        class ApplicationShortcutOverrideFilter final : public QObject {
        public:
            ApplicationShortcutOverrideFilter(QShortcut *shortcut,
                                              std::function<bool(const QWidget *)> isWindowAllowed,
                                              Qt::ShortcutContext context = Qt::ApplicationShortcut)
                : QObject(shortcut), m_shortcut(shortcut),
                  m_isWindowAllowed(std::move(isWindowAllowed)), m_context(context) {
                qApp->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject *watched, QEvent *event) override {
                if (event->type() != QEvent::ShortcutOverride || !m_shortcut->isEnabled()) {
                    return false;
                }

                const auto *keyEvent = static_cast<QKeyEvent *>(event);
                if (!m_shortcut->keys().contains(QKeySequence(keyEvent->keyCombination())))
                    return false;

                const auto *owner = qobject_cast<QWindow *>(m_shortcut->parent());
                const auto *active = QApplication::activeWindow();
                const bool windowAllowed = owner
                    ? owner == QGuiApplication::focusWindow()
                    : m_isWindowAllowed(active) && !qobject_cast<const QDialog *>(active);
                // Change the editor shortcut scope before Qt searches for matching shortcuts.
                // Foreign windows must retain their own shortcuts, not just raw key events.
                m_shortcut->setContext(windowAllowed ? m_context : Qt::WidgetShortcut);
                if (!windowAllowed)
                    return false;

                // A native popup can receive keys while its transient parent remains the key
                // window.
                const auto *destination = qobject_cast<QQuickWindow *>(watched);
                const auto *destinationInput =
                    destination ? destination->activeFocusItem() : nullptr;
                if (destination &&
                    (destination->type() == Qt::Popup ||
                     (destinationInput &&
                      destinationInput->flags().testFlag(QQuickItem::ItemAcceptsInputMethod)))) {
                    event->accept();
                    return true;
                }
                const auto *focusWindow = QGuiApplication::focusWindow();
                const bool modalBlocked = owner ? WindowDialogs::blocks(*owner)
                                                : WindowDialogs::blocks(active);
                if (isTextInput(QApplication::focusWidget()) || QApplication::activePopupWidget() ||
                    (focusWindow && focusWindow->type() == Qt::Popup) || modalBlocked) {
                    event->accept();
                    return true;
                }

                event->ignore();
                return true;
            }

        private:
            QShortcut *m_shortcut;
            std::function<bool(const QWidget *)> m_isWindowAllowed;
            Qt::ShortcutContext m_context;
        };

    } // namespace Detail

    template <typename Receiver, typename Slot>
    QShortcut *add(QWidget *owner, const QKeySequence &key, Receiver *receiver, Slot &&slot) {
        auto *shortcut = new QShortcut(key, owner);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        guardTextInput(shortcut);
        QObject::connect(shortcut, &QShortcut::activated, receiver, std::forward<Slot>(slot));
        return shortcut;
    }

    template <typename WindowPredicate, typename Receiver, typename Slot>
    QShortcut *addApplication(QWidget *owner, const QKeySequence &key,
                              WindowPredicate &&isWindowAllowed, Receiver *receiver, Slot &&slot) {
        auto *shortcut = new QShortcut(key, owner);
        shortcut->setContext(Qt::ApplicationShortcut);
        new Detail::ApplicationShortcutOverrideFilter(
            shortcut, std::forward<WindowPredicate>(isWindowAllowed));
        QObject::connect(shortcut, &QShortcut::activated, receiver, std::forward<Slot>(slot));
        return shortcut;
    }

    template <typename Receiver, typename Slot>
    QShortcut *addWindow(QWidget *owner, const QKeySequence &key, Receiver *receiver, Slot &&slot) {
        auto *shortcut = new QShortcut(key, owner);
        shortcut->setContext(Qt::WindowShortcut);
        new Detail::ApplicationShortcutOverrideFilter(
            shortcut, [owner](const QWidget *window) { return window == owner->window(); },
            Qt::WindowShortcut);
        QObject::connect(shortcut, &QShortcut::activated, receiver, std::forward<Slot>(slot));
        return shortcut;
    }

    template <typename Receiver, typename Slot>
    QShortcut *addWindow(QWindow *owner, const QKeySequence &key, Receiver *receiver, Slot &&slot) {
        auto *shortcut = new QShortcut(key, owner);
        shortcut->setContext(Qt::WindowShortcut);
        new Detail::ApplicationShortcutOverrideFilter(shortcut, {}, Qt::WindowShortcut);
        QObject::connect(shortcut, &QShortcut::activated, receiver, std::forward<Slot>(slot));
        return shortcut;
    }

} // namespace EditorShortcutUtils

#endif // EDITORSHORTCUTUTILS_H
