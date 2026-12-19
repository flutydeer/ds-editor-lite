#ifndef EDITORMODIFIERWATCHER_H
#define EDITORMODIFIERWATCHER_H

#include <QObject>
#include <Qt>

#include <functional>

// Reports momentary modifier-key changes while a pointer gesture is in flight,
// including the presses and releases that arrive with no pointer movement at all.
// A canvas may hold the pointer grab while another item has keyboard focus.
// Observe application events without consuming shortcuts or text input.
class EditorModifierWatcher final : public QObject {
public:
    explicit EditorModifierWatcher(QObject *owner,
                                   std::function<void(Qt::KeyboardModifiers)> onChanged);

    void setEnabled(bool enabled);
    [[nodiscard]] bool isEnabled() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    std::function<void(Qt::KeyboardModifiers)> m_onChanged;
    bool m_enabled = false;
};

#endif // EDITORMODIFIERWATCHER_H
