#pragma once

#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickTrackCanvas.h"

#include "Automation/CoreRuntime.h"

#include <QCursor>
#include <QPointer>
#include <QQuickWindow>

namespace NativeTracks {
    struct TrackFixture {
        GuiDocumentFixture application;
        QPoint originalCursorPosition = QCursor::pos();
        std::unique_ptr<QQuickWindow> host;
        TrackEditorView *editor = nullptr;
        QPointer<TrackCanvasItem> canvas;
        int clipId = -1;
        int firstTrackId = -1;
        int secondTrackId = -1;

        ~TrackFixture();
        Automation::CoreRuntime &runtime() const;
        Automation::CommandContext command() const;
        bool initialize(const QString &audioPath = {}, bool withEditor = false);
        Clip *clip() const;
        QPoint point(double tick, int trackIndex) const;
        int trackOfClip() const;
    };

    void moveWithButton(TrackCanvasItem &canvas, QPoint point,
                        Qt::KeyboardModifiers modifiers = {});
    void reevaluateHover(TrackCanvasItem &canvas);
}
