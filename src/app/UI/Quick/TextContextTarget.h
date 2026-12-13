#pragma once

#include "ContextMenuTarget.h"
#include <QKeySequence>
#include <QWindow>

class TextContextTarget : public ContextMenuTarget {
    Q_OBJECT

public:
    explicit TextContextTarget(QObject *parent = nullptr);
    Q_INVOKABLE QString shortcut(QKeySequence::StandardKey key) const;
    Q_INVOKABLE bool popupHasFocus(QWindow *popup) const;
    Q_INVOKABLE bool restoreEditorFocus(QWindow *popup, bool commandSelected);

private:
    QMetaObject::Connection m_focusRecovery;
};
