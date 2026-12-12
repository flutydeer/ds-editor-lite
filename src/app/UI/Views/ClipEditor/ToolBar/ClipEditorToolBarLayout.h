#pragma once

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <QKeySequence>
#include <QVariant>
#include <span>

namespace ClipToolBar {
    Q_NAMESPACE
    enum class Control { Name, Singer, Tool, Quantize, PageTurn };
    Q_ENUM_NS(Control)

    struct Entry {
        Control control;
        const char *name;
        const char *title;
        const char *glyph;
        int group, priority;
        ClipEditorGlobal::PianoRollEditMode mode = ClipEditorGlobal::Select;
        Qt::Key key = Qt::Key_unknown;
        const char *description = nullptr;
    };

    std::span<const Entry> entries();
    QVariantMap arrange(int width, int popupWidth, bool mirrored, bool hasClip, bool singing,
                        int singerWidth, int quantizeWidth);
}
