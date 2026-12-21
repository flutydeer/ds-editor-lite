#pragma once

#include "ContextMenuTarget.h"
#include <QKeySequence>

class TextContextTarget : public ContextMenuTarget {
    Q_OBJECT

public:
    explicit TextContextTarget(QObject *parent = nullptr);
    Q_INVOKABLE QString shortcut(QKeySequence::StandardKey key) const;
    Q_INVOKABLE bool restoreEditorFocus(bool commandSelected);
};
