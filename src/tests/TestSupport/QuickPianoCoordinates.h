#pragma once

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCanvasItem.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollRhiWidget.h"

namespace TestSupport {
    inline PianoRollCanvasItem *pianoCanvas(QWidget &owner) {
        auto *controller = owner.findChild<PianoRollRhiWidget *>();
        return controller ? controller->quickCanvas() : nullptr;
    }

    inline QPoint pianoPoint(const PianoRollCanvasItem &canvas, double projectTick, double key) {
        return {qRound((projectTick - canvas.startTick()) * canvas.width() /
                       (canvas.endTick() - canvas.startTick())),
                qRound(canvas.height() / 2.0 + (canvas.centerKeyIndex() - key) *
                                                   ClipEditorGlobal::noteHeight * canvas.scaleY())};
    }

    inline QPoint pianoPoint(const PianoRollRhiWidget &canvas, double projectTick, double key) {
        return pianoPoint(*canvas.quickCanvas(), projectTick, key);
    }
}
