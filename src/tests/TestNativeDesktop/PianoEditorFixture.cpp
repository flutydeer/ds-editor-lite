#include "PianoEditorFixture.h"
#include "../TestSupport/VoicebankFixture.h"

#include "AppContext.h"
#include "Controller/ClipController.h"
#include "Model/AppStatus/AppStatus.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/Tasking/TaskManager.h>

#include <QFileInfo>
#include <QTimer>
#include <QtTest/QTest>

#include <algorithm>
#include "UI/Views/Common/EditorCanvasDiagnostics.h"

namespace NativePiano {
    void sendStationaryHover(PianoRollCanvasItem &canvas, const QPoint &point) {
        QHoverEvent hover(QEvent::HoverMove, canvas.mapToScene(point), canvas.mapToGlobal(point),
                          point);
        QCoreApplication::sendEvent(&canvas, &hover);
    }

    QString windowInputState(const QQuickWindow &owner, const QQuickItem &target) {
        return QStringLiteral("ownerActive=%1 exposed=%2 targetVisible=%3 targetFocus=%4 focus=%5")
            .arg(owner.isActive())
            .arg(owner.isExposed())
            .arg(target.isVisible())
            .arg(target.hasActiveFocus())
            .arg(QDebug::toString(QGuiApplication::focusWindow()));
    }

    PianoCanvasWindow::PianoCanvasWindow() : canvas(new PianoRollCanvasItem(contentItem())) {
        ObjectContext::bind(this);
        bindEditorCanvasDiagnostics(*canvas);
        canvas->setFocus(true);
        const auto resizeCanvas = [this] { canvas->setSize(contentItem()->size()); };
        connect(contentItem(), &QQuickItem::widthChanged, canvas, resizeCanvas);
        connect(contentItem(), &QQuickItem::heightChanged, canvas, resizeCanvas);
        resizeCanvas();
    }

    void resizeCanvasWindow(QQuickItem &canvas, QSize size) {
        canvas.window()->resize(size);
        QTRY_COMPARE(canvas.size().toSize(), size);
        QGuiApplication::sync();
    }

    void typeText(QWindow *window, const QString &text) {
        for (const auto character : text)
            QTest::keyClick(window, character.toLatin1());
    }

    ExistingNoteFixture::~ExistingNoteFixture() {
        if (canvas) {
            QTest::keyClick(canvas->window(), Qt::Key_Escape);
            QTest::mouseRelease(canvas->window(), Qt::LeftButton, Qt::NoModifier,
                                canvas->boundingRect().toRect().center());
            canvas->setDataContext(nullptr);
            surface.reset();
            canvas = nullptr;
            clipController->setClip(nullptr);
        }
        QCursor::setPos(previousCursor);
    }

    Automation::CoreRuntime &ExistingNoteFixture::runtime() const {
        return *app.context->m_coreRuntime;
    }

    Automation::CommandContext ExistingNoteFixture::command() const {
        return {.expected = runtime().documentVersion(),
                .source = Automation::InvocationSource::Test};
    }

    void ExistingNoteFixture::configureInference() {
        const auto root = TestSupport::voicebankRoot();
        QVERIFY2(QFileInfo(root).isAbsolute() && QFileInfo(root).isDir(), qPrintable(root));
        QVERIFY(!TestSupport::fixtureLanguage().isEmpty());
        QVERIFY(!TestSupport::fixtureLyric().isEmpty());
        packageManager->initialize({root});
        QTRY_COMPARE_WITH_TIMEOUT(appStatus->packageModuleStatus.get(),
                                  AppStatus::ModuleStatus::Ready, 10000);
        SingerInfo singer;
        for (const auto &package : packageManager->installedPackages().successfulPackages)
            for (const auto &candidate : package.singers())
                if (candidate.singerId() == TestSupport::fixtureSingerId())
                    singer = candidate;
        QVERIFY(!singer.isEmpty() && !singer.speakers().isEmpty());
        const auto clipId = Automation::ClipId(clip->id());
        QVERIFY(runtime().parameters().selectClipSingleSpeaker(command(), clipId, singer,
                                                               singer.speakers().first()));
        QVERIFY(runtime().notes().patchWordProperties(
            command(), clipId,
            {
                {.noteId = Automation::NoteId(noteId),
                 .lyric = TestSupport::fixtureLyric(),
                 .language = TestSupport::fixtureLanguage()}
        }));
        QTRY_VERIFY_WITH_TIMEOUT(inferenceSettled(), 15000);
    }

    bool ExistingNoteFixture::inferenceSettled() const {
        qsizetype includedNotes = 0;
        for (const auto *piece : clip->pieces())
            includedNotes += piece->notes.size();
        return !clip->pieces().isEmpty() &&
               includedNotes + clip->noteInferenceErrors().size() == clip->notes().count() &&
               taskManager->tasks().isEmpty() &&
               std::all_of(clip->pieces().cbegin(), clip->pieces().cend(),
                           [](const InferPiece *piece) {
                               return !piece->dirty &&
                                      (piece->state == QStringLiteral("Acoustic.Awaiting") ||
                                       piece->state == QStringLiteral("Ready"));
                           });
    }

    void ExistingNoteFixture::initialize(const int clipLength) {
        QVERIFY2(app.initialize(), qPrintable(app.error));
        Automation::NoteDraftDto note;
        note.localStart = 480;
        note.length = 480;
        note.keyIndex = 60;
        note.lyric = QStringLiteral("la");
        note.language = QStringLiteral("eng");
        Automation::ClipDraftDto draft;
        draft.type = Automation::ClipDraftDto::Type::Singing;
        draft.properties.length = clipLength;
        draft.properties.clipLen = clipLength;
        draft.notes.append(note);
        Automation::TrackDraftDto track;
        track.name = QStringLiteral("Existing note");
        track.clips.append(draft);
        QVERIFY(runtime().project().insertTrack(command(), 0, track));
        clip = dynamic_cast<SingingClip *>(
            *app.context->m_appModel->tracks().first()->clips().begin());
        QVERIFY(clip);
        QCOMPARE(clip->notes().count(), 1);
        noteId = (*clip->notes().begin())->id();
        clipController->setClip(clip);
        appStatus->activeClipId = clip->id();
        appStatus->pianoRollQuantize = 16;
        appStatus->pianoRollQuantizeEnabled = true;
        surface = std::make_unique<PianoCanvasWindow>();
        canvas = surface->canvas;
        canvas->setDataContext(clip);
        canvas->setEditMode(ClipEditorGlobal::Select);
        QObject::connect(canvas, &EditorCanvasItem::backendFailed, canvas,
                         [this](const QString &reason) { backendError = reason; });
        submitted = std::make_unique<QSignalSpy>(canvas, &EditorCanvasItem::frameSubmitted);
        TestSupport::placeWindowOnScreen(*surface, {900, 500});
        surface->show();
        QTRY_VERIFY2(canvas->window() && canvas->window()->isExposed(),
                     qPrintable(windowInputState(*surface, *canvas)));
        // Cocoa activation alone does not bring an inactive application forward.
        surface->raise();
        surface->requestActivate();
        QTRY_VERIFY2(surface->isActive(), qPrintable(windowInputState(*surface, *canvas)));
        waitForFrame();
        if (QTest::currentTestFailed())
            return;
        canvas->forceActiveFocus();
        QTRY_VERIFY2(canvas->hasActiveFocus(), qPrintable(windowInputState(*surface, *canvas)));
        QVERIFY(canvas->setViewScale(1, 1));
        QVERIFY(canvas->centerAt(1920, 60));
        QTRY_VERIFY(canvas->startTick() < 480 && canvas->endTick() > 1440);
        historyManager->reset();
    }

    QPoint ExistingNoteFixture::pointFor(double tick, double key) const {
        return TestSupport::pianoPoint(*canvas, tick, key);
    }

    void ExistingNoteFixture::addSecondNote() {
        Automation::NoteDraftDto draft;
        draft.localStart = 1200;
        draft.length = 480;
        draft.keyIndex = 62;
        draft.lyric = QStringLiteral("li");
        draft.language = QStringLiteral("eng");
        QVERIFY(runtime().notes().insertNotes(command(), Automation::ClipId(clip->id()), {draft}));
        QCOMPARE(clip->notes().count(), 2);
        for (const auto *note : clip->notes()) {
            if (note->id() != noteId)
                secondNoteId = note->id();
        }
        QVERIFY(secondNoteId >= 0);
        waitForFrame();
        historyManager->reset();
    }

    void ExistingNoteFixture::hoverAt(const QPoint &position) const {
        QCursor::setPos(canvas->mapToGlobal(position).toPoint());
        QCoreApplication::processEvents();
        QTest::mouseMove(canvas->window(), position);
    }

    void ExistingNoteFixture::waitForFrame(QEventLoop::ProcessEventsFlags flags) const {
        // Input dispatch may already have presented an earlier pending frame.
        const auto count = submitted->size();
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(canvas, &EditorCanvasItem::frameSubmitted, &loop, &QEventLoop::quit);
        QObject::connect(canvas, &EditorCanvasItem::backendFailed, &loop, &QEventLoop::quit);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        canvas->requestFrame();
        if (submitted->size() == count && backendError.isEmpty()) {
            timeout.start(5000);
            loop.exec(flags);
        }
        QVERIFY2(backendError.isEmpty(), qPrintable(backendError));
        QVERIFY(submitted->size() > count);
    }
}
