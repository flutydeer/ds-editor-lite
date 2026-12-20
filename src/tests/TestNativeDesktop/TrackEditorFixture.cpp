#include "TrackEditorFixture.h"
#include "Controller/ClipController.h"
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QCursor>
#include <QtTest/QTest>

namespace NativeTracks {
    TrackFixture::~TrackFixture() {
        if (canvas) {
            QTest::keyClick(host.get(), Qt::Key_Escape);
            TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier,
                                           canvas->boundingRect().center());
        }
        host.reset();
        QCursor::setPos(originalCursorPosition);
        if (application.context) {
            clipController->setClip(nullptr);
            trackController->setPresentationWindow(nullptr);
        }
    }

    Automation::CoreRuntime &TrackFixture::runtime() const {
        return *application.context->m_coreRuntime;
    }

    Automation::CommandContext TrackFixture::command() const {
        return {.expected = runtime().documentVersion(),
                .source = Automation::InvocationSource::Test};
    }

    bool TrackFixture::initialize(const QString &audioPath, bool withEditor) {
        if (!application.attachToApplication())
            return false;
        if (withEditor) {
            auto workspace = std::make_unique<TestSupport::TrackEditorWindow>();
            editor = &workspace->editor();
            canvas = editor->canvas();
            host = std::move(workspace);
        } else {
            auto canvasWindow = std::make_unique<TestSupport::TrackCanvasWindow>();
            canvas = &canvasWindow->canvas();
            host = std::move(canvasWindow);
        }
        if (!canvas) {
            application.error = QStringLiteral("The track canvas was not created");
            return false;
        }
        auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
        Automation::ClipDraftDto clip;
        clip.properties.name = QStringLiteral("Movable phrase");
        clip.properties.start = 480;
        clip.properties.length = 1920;
        clip.properties.clipLen = 960;
        Automation::NoteDraftDto note;
        note.localStart = 120;
        note.length = 480;
        note.keyIndex = 60;
        note.lyric = QStringLiteral("la");
        note.language = QStringLiteral("eng");
        clip.notes = {note};
        if (!audioPath.isEmpty()) {
            clip.type = Automation::ClipDraftDto::Type::Audio;
            clip.notes.clear();
            clip.audioPath = audioPath;
            clip.properties.trimStartMs = 0;
            clip.properties.playLengthMs = 1000;
            clip.properties.materialLengthMs = 1000;
        }
        Automation::TrackDraftDto first;
        first.name = QStringLiteral("Source");
        first.clips.append(clip);
        Automation::TrackDraftDto second;
        second.name = QStringLiteral("Destination");
        document.tracks = {first, second};
        const auto created = runtime().documents().commitNewDocument(command(), document);
        if (!created) {
            application.error = created.getError().message;
            return false;
        }
        const auto tracks = application.context->m_appModel->tracks();
        firstTrackId = tracks[0]->id();
        secondTrackId = tracks[1]->id();
        clipId = (*tracks[0]->clips().begin())->id();
        host->resize(withEditor ? QSize(1200, 500) : QSize(1000, 400));
        host->show();
        host->requestActivate();
        canvas->forceActiveFocus();
        canvas->setViewScale(2.0, 1.0);
        canvas->centerAt(1920, 0.5);
        historyManager->reset();
        return true;
    }

    Clip *TrackFixture::clip() const {
        return application.context->m_appModel->findClipById(clipId);
    }

    QPoint TrackFixture::point(double tick, int trackIndex) const {
        return {qRound((tick - canvas->startTick()) * canvas->width() /
                       (canvas->endTick() - canvas->startTick())),
                qRound((trackIndex + 0.5) * TracksEditorGlobal::trackHeight * canvas->scaleY() -
                       canvas->logicalVisibleRect().top())};
    }

    int TrackFixture::trackOfClip() const {
        int index = -1;
        application.context->m_appModel->findClipById(clipId, index);
        return index;
    }

    void moveWithButton(TrackCanvasItem &canvas, QPoint point, Qt::KeyboardModifiers modifiers) {
        // Native cursor events and auto-scroll must observe the synthetic drag position.
        QCursor::setPos(canvas.mapToGlobal(point).toPoint());
        QCoreApplication::processEvents();
        QMouseEvent move(QEvent::MouseMove, canvas.mapToScene(point), canvas.mapToGlobal(point),
                         Qt::NoButton, Qt::LeftButton, modifiers);
        QApplication::sendEvent(canvas.window(), &move);
    }

    void reevaluateHover(TrackCanvasItem &canvas) {
        // Layout and frame updates can re-evaluate hover while a button owns the drag.
        const auto idle = canvas.boundingRect().center();
        QHoverEvent hover(QEvent::HoverMove, idle, canvas.mapToGlobal(idle), idle);
        QCoreApplication::sendEvent(&canvas, &hover);
    }
}
