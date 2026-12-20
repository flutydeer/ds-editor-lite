#ifndef EDITORSHORTCUTUTILS_H
#define EDITORSHORTCUTUTILS_H

#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QShortcut>
#include <lite/GUI/Utils/WindowDialogs.h>
#include "UI/Quick/PopupWindowStyle.h"
#include <utility>

namespace EditorShortcutUtils {
    namespace Detail {
        class WindowShortcut final : public QShortcut {
        public:
            WindowShortcut(const QKeySequence &key, QWindow *window)
                : QShortcut(key, window), m_window(window) {
                qGuiApp->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject *watched, QEvent *event) override {
                if (event->type() != QEvent::ShortcutOverride || !isEnabled())
                    return false;
                const auto *keyEvent = static_cast<QKeyEvent *>(event);
                if (!keys().contains(QKeySequence(keyEvent->keyCombination())))
                    return false;

                const auto *focus = QGuiApplication::focusWindow();
                const bool ownsFocus = focus == m_window;
                // A different window must be able to use the same shortcut.
                setContext(ownsFocus ? Qt::WindowShortcut : Qt::WidgetShortcut);
                if (!ownsFocus)
                    return false;
                if (PopupWindowStyle::hasOpenPopup(m_window)) {
                    event->setAccepted(true);
                    return true;
                }

                // A popup can receive the key while its transient parent keeps native focus.
                const auto *target = qobject_cast<const QWindow *>(watched);
                const auto *focusItem = qobject_cast<QQuickItem *>(QGuiApplication::focusObject());
                event->setAccepted(acceptsText(focusItem) || isPopupOrTextEntry(target) ||
                                   isPopupOrTextEntry(focus) || WindowDialogs::blocks(*m_window));
                return true;
            }

        private:
            static bool acceptsText(const QQuickItem *item) {
                return item && item->flags().testFlag(QQuickItem::ItemAcceptsInputMethod);
            }

            static bool isPopupOrTextEntry(const QWindow *window) {
                const auto *scene = qobject_cast<const QQuickWindow *>(window);
                return window && (window->type() == Qt::Popup ||
                                  (scene && acceptsText(scene->activeFocusItem())));
            }

            QWindow *m_window;
        };
    }

    template <typename Receiver, typename Slot>
    QShortcut *addWindow(QWindow *owner, const QKeySequence &key, Receiver *receiver, Slot &&slot) {
        auto *shortcut = new Detail::WindowShortcut(key, owner);
        QObject::connect(shortcut, &QShortcut::activated, receiver, std::forward<Slot>(slot));
        return shortcut;
    }
}

#endif // EDITORSHORTCUTUTILS_H
