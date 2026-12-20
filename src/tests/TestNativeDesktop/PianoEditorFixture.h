#pragma once

#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/GuiAppFixture.h"

#include "Automation/CoreRuntime.h"

#include <QCursor>
#include <QEventLoop>
#include <QSignalSpy>

namespace NativePiano {
    void sendStationaryHover(PianoRollCanvasItem &canvas, const QPoint &point);
    QString windowInputState(const QQuickWindow &owner, const QQuickItem &target);
    void resizeCanvasWindow(QQuickItem &canvas, QSize size);
    void typeText(QWindow *window, const QString &text);

    class PianoCanvasWindow final : public QQuickWindow {
    public:
        PianoCanvasWindow();

        PianoRollCanvasItem *const canvas;
    };

    struct ExistingNoteFixture {
        ~ExistingNoteFixture();
        Automation::CoreRuntime &runtime() const;
        Automation::CommandContext command() const;
        void configureInference();
        bool inferenceSettled() const;
        void initialize(const int clipLength = 3840);
        QPoint pointFor(double tick, double key) const;
        void addSecondNote();
        void hoverAt(const QPoint &position) const;
        void waitForFrame(QEventLoop::ProcessEventsFlags flags = QEventLoop::AllEvents) const;

        GuiDocumentFixture app;
        SingingClip *clip = nullptr;
        int noteId = -1;
        int secondNoteId = -1;
        std::unique_ptr<PianoCanvasWindow> surface;
        PianoRollCanvasItem *canvas = nullptr;
        std::unique_ptr<QSignalSpy> submitted;
        QString backendError;
        QPoint previousCursor = QCursor::pos();
    };
}
