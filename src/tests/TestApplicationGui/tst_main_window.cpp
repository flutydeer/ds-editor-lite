#include "tst_application_gui.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/QuickClipToolbar.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/PanelControls.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/MainWindowFixture.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/TrackController.h"
#include "Controller/ClipController.h"
#include "Controller/UndoRedoController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Import/DocumentImportController.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Note/QuantizeDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "Controller/EditorViewController.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorGraphicsView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/SpeakerMixEditorView.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/ClipEditor/PianoRoll/NoteView.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/Common/TransportPopupWindow.h"
#include "UI/Views/MainTitleBar/MainMenuView.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Views/MainTitleBar/ProjectPopupWindow.h"
#include "UI/Views/MixConsole/MixConsoleView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListView.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/MainWindow.h"
#include "UI/Utils/QuickMenu.h"
#include "Utils/UiLanguageManager.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/SwitchButton.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/History/ActionSequence.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectConverters/MidiConverter.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QAbstractButton>
#include <QAccessible>
#include <QAction>
#include <QComboBox>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QClipboard>
#include <QLineEdit>
#include <QLabel>
#include <QCursor>
#include <QToolButton>
#include <QVBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#ifdef Q_OS_WIN
#  include <QOperatingSystemVersion>
#  include <dwmapi.h>
#endif
#include <QPointer>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSignalSpy>
#include <QQuickItem>
#include <QQmlProperty>
#include <QQuickWidget>
#include "../TestSupport/MainMenuControls.h"
#include "QuickParameterInputs.h"
#include <QQuickView>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>
#include <QtTest/QTest>

#include <cmath>

using TestSupport::MainWindowFixture;

void ApplicationGuiTests::newProjectKeepsTheArrangementMarginBeforeTheWindowIsShown() {
    MainWindowFixture main;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));

    main.show();
    if (QTest::currentTestFailed())
        return;
    auto *trackPanel = main.window->findChild<TrackEditorView *>();
    auto *canvas = main.window->findChild<TrackCanvasItem *>();
    QVERIFY(trackPanel && canvas && trackPanel->panelVisible());
    QCOMPARE(trackPanel->viewState().horizontalScale, 1.0);
    QVERIFY(canvas->startTick() < 0.0 && canvas->endTick() > 0.0);
}

void ApplicationGuiTests::emptyPianoRollKeepsTheKeyboardCenteredUntilScrolled() {
    MainWindowFixture main;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(true)));
    main.show();
    if (QTest::currentTestFailed())
        return;
    auto *piano = TestSupport::pianoCanvas(*main.window);
    QVERIFY(piano && piano->isVisible());
    const auto initialSize = main.window->size();
    const auto changePanelHeight = [&] {
        const auto previous = piano->height();
        main.window->resize(initialSize.width(), main.window->height() - 80);
        QTRY_VERIFY(piano->height() < previous);
    };
    changePanelHeight();
    // The middle of the 128-key keyboard is halfway between keys 63 and 64.
    QVERIFY(qAbs(piano->centerKeyIndex() - 63.5) < 0.05);
    QVERIFY(piano->centerAt(480, 40));
    const auto topKey = piano->topKeyIndex();
    changePanelHeight();
    QCOMPARE(piano->topKeyIndex(), topKey);
}

void ApplicationGuiTests::openingZeroLengthSingingClipPreservesTheNextProjectViewport() {
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto preserveFailureFiles = qScopeGuard([&] {
        if (QTest::currentTestFailed())
            files.setAutoRemove(false);
    });
    AppModel source;
    auto *track = new Track;
    auto *clip = new SingingClip;
    clip->setLength(0);
    clip->setClipLen(0);
    track->insertClip(clip);
    QVERIFY(source.appendTrack(track));
    DspxProjectConverter converter;
    QString error;
    const auto emptyPath = files.filePath(QStringLiteral("empty-singing-clip.dspx"));
    QVERIFY2(converter.save(emptyPath, &source, error), qPrintable(error));
    clip->setLength(3840);
    clip->setClipLen(3840);
    auto *note = new Note;
    note->setLocalStart(480);
    note->setLength(480);
    note->setKeyIndex(60);
    note->setLyric(QStringLiteral("la"));
    clip->insertNote(note);
    const auto normalPath = files.filePath(QStringLiteral("normal-singing-clip.dspx"));
    QVERIFY2(converter.save(normalPath, &source, error), qPrintable(error));

    MainWindowFixture main;
    main.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    auto *pianoView = main.window->findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoView);
    auto *piano = pianoView;
    QVERIFY(piano);
    const auto original = runtime.documentVersion().documentId;
    documentWorkflowController->requestOpen(emptyPath);
    QTRY_VERIFY_WITH_TIMEOUT(!documentWorkflowController->busy() &&
                                 runtime.documentVersion().documentId != original,
                             10000);
    QVERIFY(clipController->clip());
    QCOMPARE(clipController->clip()->length(), 0);
    QVERIFY(std::isfinite(piano->scaleX()) && piano->scaleX() > 0.0);
    QVERIFY(std::isfinite(piano->endTick()) && piano->endTick() > piano->startTick());
    const auto emptyDocument = runtime.documentVersion().documentId;
    documentWorkflowController->requestOpen(normalPath);
    QTRY_VERIFY_WITH_TIMEOUT(!documentWorkflowController->busy() &&
                                 runtime.documentVersion().documentId != emptyDocument,
                             10000);
    QCOMPARE(TestSupport::pianoCanvas(*main.window), piano);
    auto *loaded = dynamic_cast<SingingClip *>(clipController->clip());
    QVERIFY(loaded);
    QCOMPARE(loaded->notes().count(), 1);
    QTRY_VERIFY(piano->isVisible());
    auto *surface = piano->window();
    QVERIFY(surface && surface->isVisible());
    QVERIFY(std::isfinite(piano->scaleX()) && piano->scaleX() > 0.0);
    QVERIFY(std::isfinite(piano->startTick()) && std::isfinite(piano->endTick()));
    QVERIFY(piano->endTick() > piano->startTick());
    const auto *loadedNote = *loaded->notes().begin();
    const auto noteId = loadedNote->id();
    const auto position = TestSupport::pianoPoint(
        *piano, loaded->start() + loadedNote->localStart() + loadedNote->length() * 0.5,
        loadedNote->keyIndex());
    QVERIFY(piano->contains(position));
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                      piano->mapToScene(position).toPoint());
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{noteId});
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

namespace {
    void createDroppedProject(const QString &path) {
        AppModel source;
        auto *track = new Track;
        track->setName(QStringLiteral("Dropped track"));
        auto *clip = new SingingClip;
        clip->setLength(1920);
        clip->setClipLen(1920);
        auto *note = new Note(clip);
        note->setLocalStart(0);
        note->setLength(480);
        note->setKeyIndex(64);
        note->setLyric(QStringLiteral("la"));
        clip->insertNote(note);
        track->insertClip(clip);
        QVERIFY(source.appendTrack(track));
        DspxProjectConverter converter;
        QString error;
        QVERIFY2(converter.save(path, &source, error), qPrintable(error));
    }

    void dropFiles(QObject &receiver, const QList<QUrl> &urls, QPoint position = {20, 20}) {
        QMimeData mime;
        mime.setUrls(urls);
        QDragEnterEvent enter(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&receiver, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(position, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&receiver, &drop);
        QVERIFY(drop.isAccepted());
    }

    using TestSupport::clickPanelButton;

    using TestSupport::clickMenuRow;
    using TestSupport::openMainMenu;

    void clickMainMenuAction(MainWindow &window, const char *text, const char *submenu = nullptr) {
        auto *bar = window.menuView();
        QVERIFY(bar);
        QuickMenu *owner = nullptr;
        QuickMenu *parentMenu = nullptr;
        QAction *choice = nullptr;
        for (auto *menuAction : bar->actions()) {
            if (auto *menu = QuickMenu::fromAction(menuAction)) {
                auto *actionsMenu = menu;
                if (submenu) {
                    actionsMenu = nullptr;
                    for (auto *action : menu->actions()) {
                        if (QuickMenu::fromAction(action) && action->text() ==
                                                  QCoreApplication::translate(
                                                      "MainMenuViewPrivate", submenu))
                            actionsMenu = QuickMenu::fromAction(action);
                    }
                    if (!actionsMenu)
                        continue;
                }
                for (auto *action : actionsMenu->actions()) {
                    if (action->text() ==
                        QCoreApplication::translate("MainMenuViewPrivate", text)) {
                        owner = actionsMenu;
                        parentMenu = menu;
                        choice = action;
                    }
                }
            }
        }
        QVERIFY(owner);
        QVERIFY(choice);
        QVERIFY(choice->isEnabled());
        openMainMenu(*bar, *parentMenu);
        if (QTest::currentTestFailed())
            return;
        if (parentMenu != owner)
            clickMenuRow(*bar, *parentMenu, *owner->menuAction());
        if (!QTest::currentTestFailed())
            clickMenuRow(*bar, *owner, *choice);
    }

    void openAppearanceFromMenu(MainWindow &window) {
        clickMainMenuAction(window, "A&ppearance...");
    }

    void clickPanelTab(BottomPanelView &panel, const QString &name) {
        auto *tabs = panel.titleBar();
        int index = -1;
        for (int i = 0; i < tabs->tabCount(); ++i) {
            if (tabs->tabText(i) == name)
                index = i;
        }
        QVERIFY(index >= 0);
        const auto rect = tabs->tabRect(index);
        QVERIFY(rect.isValid());
        auto *root = tabs->quickContent();
        auto *window = root->window();
        const auto point = window->mapFromGlobal(root->mapToGlobal(rect.center())).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
    }
}

void ApplicationGuiTests::cancelingMainWindowClosePreservesTheEditableDocument_data() {
    QTest::addColumn<bool>("cancelSavePicker");
    QTest::newRow("cancel-save-decision") << false;
    QTest::newRow("cancel-save-picker") << true;
}

void ApplicationGuiTests::cancelingMainWindowClosePreservesTheEditableDocument() {
    QFETCH(bool, cancelSavePicker);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    auto *track = context->m_appModel->tracks().first();
    QVERIFY(runtime.project().renameTrack(commandContext(), Automation::TrackId(track->id()),
                                          QStringLiteral("Unsaved close decision")));
    QVERIFY(!historyManager->isOnSavePoint());
    const auto version = runtime.documentVersion();
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    QSignalSpy approved(documentWorkflowController,
                        &DocumentWorkflowController::terminationApproved);
    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    bool answered = false;
    bool pickerCanceled = false;
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, host.window.get(), [&] {
        QPointer<QDialog> dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        const auto dismissOnFailure = qScopeGuard([&] {
            if (QTest::currentTestFailed() && dialog) {
                answer.stop();
                dialog->reject();
            }
        });
        if (auto *picker = qobject_cast<QFileDialog *>(dialog.data())) {
            QVERIFY(cancelSavePicker && answered);
            auto *buttons = picker->findChild<QDialogButtonBox *>();
            QVERIFY(buttons && buttons->button(QDialogButtonBox::Cancel));
            answer.stop();
            pickerCanceled = true;
            QTest::mouseClick(buttons->button(QDialogButtonBox::Cancel), Qt::LeftButton);
            return;
        }
        if (answered)
            return;
        const auto label = cancelSavePicker ? MainWindow::tr("Save") : MainWindow::tr("Cancel");
        Button *choice = nullptr;
        for (auto *button : dialog->findChildren<Button *>()) {
            if (button->text() == label)
                choice = button;
        }
        QVERIFY(choice);
        answered = true;
        if (!cancelSavePicker)
            answer.stop();
        QTest::mouseClick(choice, Qt::LeftButton);
    });
    answer.start();
    QVERIFY(!host.window->close());
    QTRY_VERIFY(answered && (!cancelSavePicker || pickerCanceled) &&
                !documentWorkflowController->busy());
    QVERIFY(approved.isEmpty());
    QVERIFY(host.window->isVisible());
    QVERIFY(host.window->title().startsWith(QStringLiteral("● ")));
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QVERIFY(!historyManager->isOnSavePoint());
    QVERIFY(documentWorkflowController->projectPath().isEmpty());
    QVERIFY(runtime.project().renameTrack(commandContext(), Automation::TrackId(track->id()),
                                          QStringLiteral("Editing continued")));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
}

void ApplicationGuiTests::mainMenuQuantizationUsesTheChosenScopeAndOptions_data() {
    QTest::addColumn<bool>("selectFirst");
    QTest::addColumn<bool>("quantizeStart");
    QTest::addColumn<bool>("accept");
    QTest::newRow("selected-starts") << true << true << true;
    QTest::newRow("all-lengths") << false << false << true;
    QTest::newRow("cancel") << true << true << false;
}

void ApplicationGuiTests::mainMenuQuantizationUsesTheChosenScopeAndOptions() {
    QFETCH(bool, selectFirst);
    QFETCH(bool, quantizeStart);
    QFETCH(bool, accept);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    Automation::NoteDraftDto first;
    first.localStart = 73;
    first.length = 170;
    first.keyIndex = 60;
    first.lyric = QStringLiteral("first");
    first.language = QStringLiteral("eng");
    auto second = first;
    second.localStart = 650;
    second.length = 190;
    second.keyIndex = 64;
    second.lyric = QStringLiteral("second");
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {first, second}));
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 2);
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *editor = window.findChild<ClipEditorView *>();
    QVERIFY(editor);
    editor->onActiveClipChanged(singingClip->id());
    auto *pianoView = editor->findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoView);
    auto *canvas = pianoView;
    QTRY_VERIFY(editor->hasActiveSingingClip() && canvas && canvas->isVisible());
    QVERIFY(window.setPianoRollScale(1.0, 1.0));
    QVERIFY(window.centerPianoRollAt(1920, 62));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    auto *surface = canvas->window();
    QVERIFY(surface && surface->isVisible());
    canvas->setEditMode(ClipEditorGlobal::Select);
    if (selectFirst) {
        const auto position = TestSupport::pianoPoint(*canvas, singingClip->start() + 150, 60);
        QVERIFY(canvas->contains(position));
        QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                          canvas->mapToScene(position).toPoint());
    }
    QCOMPARE(appStatus->selectedNotes.get(),
             selectFirst ? QList<int>{notes.first()->id()} : QList<int>{});
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    bool answered = false;
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, &window, [&] {
        auto *dialog = qobject_cast<QuantizeDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        answer.stop();
        const auto close = qScopeGuard([&] {
            if (dialog->isVisible())
                dialog->reject();
        });
        auto *view = dialog->findChild<QQuickWidget *>("quantizeForm");
        QVERIFY(view && view->rootObject());
        QTRY_VERIFY(dialog->isActiveWindow());
        const auto control = [view](const char *name) {
            return view->rootObject()->findChild<QQuickItem *>(QString::fromLatin1(name));
        };
        auto *grid = control("quantizeGrid");
        auto *start = control("quantizeStart");
        auto *length = control("quantizeLength");
        QVERIFY(grid);
        QVERIFY(start && length);
        QCOMPARE(grid->property("displayText").toString(), QStringLiteral("1/16"));
        view->setFocus(Qt::TabFocusReason);
        grid->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(grid->hasActiveFocus());
        QTest::keyClick(dialog->windowHandle(), Qt::Key_Up);
        QCOMPARE(grid->property("displayText").toString(), QStringLiteral("1/8"));
        QVERIFY(dialog->quantizeStart() && dialog->quantizeLength());
        auto *unchecked = quantizeStart ? length : start;
        unchecked->forceActiveFocus(Qt::TabFocusReason);
        QTRY_VERIFY(unchecked->hasActiveFocus());
        QTest::keyClick(dialog->windowHandle(), Qt::Key_Space);
        QCOMPARE(dialog->quantizeStart(), quantizeStart);
        QCOMPARE(dialog->quantizeLength(), !quantizeStart);
        QCOMPARE(runtime.documentVersion(), before);
        answered = true;
        QTest::mouseClick(accept ? static_cast<QWidget *>(dialog->okButton())
                                 : static_cast<QWidget *>(dialog->cancelButton()),
                          Qt::LeftButton);
    });
    answer.start();
    clickMainMenuAction(window, "Quantize...");
    answer.stop();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(answered);
    if (accept) {
        QCOMPARE(notes.first()->localStart(), quantizeStart ? 0 : first.localStart);
        QCOMPARE(notes.first()->length(), quantizeStart ? first.length : 240);
        QCOMPARE(notes.last()->localStart(), second.localStart);
        QCOMPARE(notes.last()->length(), selectFirst ? second.length : 240);
        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        QVERIFY(runtime.history().undo(commandContext()));
    } else {
        QCOMPARE(runtime.documentVersion(), before);
    }
    QCOMPARE(notes.first()->localStart(), first.localStart);
    QCOMPARE(notes.first()->length(), first.length);
    QCOMPARE(notes.last()->localStart(), second.localStart);
    QCOMPARE(notes.last()->length(), second.length);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::mainMenuPitchSourceCancellationKeepsDocument() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    const auto path = dataRoot.filePath(QStringLiteral("menu-pitch-source.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.125f)));
    auto &runtime = *context->m_coreRuntime;
    Automation::ClipDraftDto audio;
    audio.type = Automation::ClipDraftDto::Type::Audio;
    audio.properties.name = QStringLiteral("Pitch source");
    audio.properties.length = 120;
    audio.properties.clipLen = 120;
    audio.audioPath = path;
    const auto inserted =
        runtime.project().insertClips(commandContext(), {
                                                            {.trackId = trackId, .clip = audio}
    });
    QVERIFY(inserted);
    QVERIFY(!inserted.get().affectedObjects.isEmpty());
    const auto sourceId = inserted.get().affectedObjects.first().value;
    auto *sourceClip = qobject_cast<AudioClip *>(context->m_appModel->findClipById(sourceId));
    QVERIFY(sourceClip);
    QTRY_COMPARE(sourceClip->audioInfo().frames, 4800);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    historyManager->reset();
    host.window->requestActivate();
    QTRY_VERIFY(host.window->isActive());
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto tasksBefore = runtime.automationTasks().list(before.documentId);
    const auto *undoBefore = historyManager->nextUndoEntry();
    bool answered = false;
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, host.window.get(), [&] {
        auto *dialog = qobject_cast<ExtractPitchParamDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        answer.stop();
        const auto close = qScopeGuard([&] {
            if (dialog->isVisible())
                dialog->reject();
        });
        auto *view = dialog->findChild<QQuickWidget *>(QStringLiteral("pitchSources"));
        QVERIFY(view && view->rootObject());
        QVERIFY(QTest::qWaitForWindowFocused(dialog));
        QQuickItem *row = nullptr;
        QTRY_VERIFY(row = TestSupport::findQuickItem(view->rootObject(), [&](QQuickItem *item) {
            return item->property("modelData").toString().contains(sourceClip->path());
        }));
        QTest::mouseClick(view, Qt::LeftButton, {},
                          row->mapToScene(QPointF(16, row->height() / 2)).toPoint());
        QTRY_COMPARE(dialog->selectedClipId, sourceId);
        QTest::keyClick(view, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->isVisible());
        QCOMPARE(dialog->result(), QDialog::Rejected);
        QCOMPARE(dialog->selectedClipId, -1);
        answered = true;
    });
    answer.start();
    clickMainMenuAction(*host.window, "Extract pitch parameter...");
    answer.stop();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(answered);
    QCOMPARE(runtime.automationTasks().list(before.documentId), tasksBefore);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoBefore);
}

void ApplicationGuiTests::pianoEditControlsFollowTheVisibleSelectionAndUndo() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    Automation::NoteDraftDto first;
    first.localStart = 480;
    first.length = 480;
    first.keyIndex = 60;
    first.lyric = QStringLiteral("first");
    auto second = first;
    second.localStart = 1200;
    second.keyIndex = 64;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        {first, second}));
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 2);
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *editor = window.findChild<ClipEditorView *>();
    QVERIFY(editor);
    editor->onActiveClipChanged(singingClip->id());
    auto *pianoView = editor->findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoView);
    auto *piano = pianoView;
    QTRY_VERIFY(editor->hasActiveSingingClip() && piano && piano->isVisible());
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();
    clickMainMenuAction(window, "Select &all");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(appStatus->selectedNotes.get().size(), 2);
    QVERIFY(appStatus->selectedNotes.get().contains(notes.first()->id()));
    QVERIFY(appStatus->selectedNotes.get().contains(notes.last()->id()));
    QCOMPARE(runtime.documentVersion(), before);
    clickMainMenuAction(window, "Move an octave up");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(notes.first()->keyIndex(), 72);
    QCOMPARE(notes.last()->keyIndex(), 76);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    clickMainMenuAction(window, "Move an octave down");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(notes.first()->keyIndex(), first.keyIndex);
    QCOMPARE(notes.last()->keyIndex(), second.keyIndex);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(notes.first()->keyIndex(), 72);
    QCOMPARE(notes.last()->keyIndex(), 76);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(notes.first()->keyIndex(), first.keyIndex);
    QCOMPARE(notes.last()->keyIndex(), second.keyIndex);
    QVERIFY(!historyManager->canUndo());

    auto *toolbar = editor->toolbarView();
    auto *surface = piano->window();
    QVERIFY(toolbar && surface && surface->isVisible());
    auto *quantize = TestSupport::ClipBar::control(*toolbar, "cbPianoRollQuantize");
    QVERIFY(quantize);
    const auto originalQuantize = int(appStatus->pianoRollQuantize);
    const auto originalQuantizeEnabled = bool(appStatus->pianoRollQuantizeEnabled);
    const auto restoreQuantize = qScopeGuard([&] {
        editorViewController->setPianoRollQuantize(originalQuantize, originalQuantizeEnabled);
    });
    const auto beforeTools = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    auto *choice = TestSupport::findQuickItem(quantize, [](const QQuickItem *item) {
        return item->property("popup").value<QObject *>() != nullptr;
    });
    QVERIFY(choice);
    auto *popup = choice->property("popup").value<QObject *>();
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    const bool nativePopup = QGuiApplication::platformName() != QStringLiteral("offscreen");
    for (const int index : {1, 0}) {
        window.requestActivate();
        QTRY_VERIFY(window.isActive());
        if (quantize->property("overflow").toBool() && !quantize->isVisible()) {
            const int group = quantize->property("spec").toMap().value("group").toInt();
            auto *more = TestSupport::ClipBar::more(*toolbar, group);
            QVERIFY(more && more->isVisible());
            TestSupport::ClipBar::click(*toolbar, more);
        }
        QTRY_VERIFY(choice->isVisible() && choice->isEnabled() && choice->window());
        auto *choiceWindow = choice->window();
        if (nativePopup) {
            const auto point = choice->mapToScene(choice->boundingRect().center()).toPoint();
            QVERIFY(QRect(QPoint(), choiceWindow->size()).contains(point));
            QTest::mouseMove(choiceWindow, point);
            QTest::mouseClick(choiceWindow, Qt::LeftButton, Qt::NoModifier, point);
            QTRY_VERIFY(popup->property("visible").toBool() && choices->window());
            QQuickItem *option = nullptr;
            QTRY_VERIFY(QMetaObject::invokeMethod(choices, "itemAtIndex",
                                                qReturnArg(option), index) &&
                        option && option->window() && option->isVisible() && option->isEnabled());
            QTest::mouseClick(option->window(), Qt::LeftButton, Qt::NoModifier,
                              option->mapToScene(option->boundingRect().center()).toPoint());
            QTRY_VERIFY(!popup->property("visible").toBool());
        } else {
            // Offscreen gives the native popup focus and Qt closes the combo on focus loss.
            choice->forceActiveFocus(Qt::TabFocusReason);
            QTRY_COMPARE(choiceWindow->activeFocusItem(), choice);
            QTest::keyClick(choiceWindow, index == 0 ? Qt::Key_Home : Qt::Key_End);
        }
        QTRY_COMPARE(bool(appStatus->pianoRollQuantizeEnabled), index != 0);
    }
    QVERIFY(window.centerPianoRollAt(singingClip->start() + 720, 60));
    const auto clickTool = [&](const char *name, const ClipEditorGlobal::PianoRollEditMode mode) {
        auto *button = TestSupport::ClipBar::control(*toolbar, name);
        QVERIFY(button && button->isVisible() && button->isEnabled());
        TestSupport::ClipBar::click(*toolbar, button);
        QVERIFY(button->property("checked").toBool());
        QCOMPARE(toolbar->editMode(), mode);
    };
    const auto notePoint = [&](const int id) {
        const auto *note = singingClip->findNoteById(id);
        return note ? TestSupport::pianoPoint(*piano, singingClip->start() + note->localStart() +
                                                        note->length() * 0.5, note->keyIndex())
                    : QPoint(-1, -1);
    };
    clickTool("btnArrow", ClipEditorGlobal::Select);
    if (QTest::currentTestFailed())
        return;
    const auto firstId = notes.first()->id();
    const auto firstPoint = notePoint(firstId);
    QVERIFY(piano->contains(firstPoint));
    const auto firstScenePoint = piano->mapToScene(firstPoint).toPoint();
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier, firstScenePoint);
    QCOMPARE(appStatus->selectedNotes.get(), QList<int>{firstId});
    QCOMPARE(runtime.documentVersion(), beforeTools);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    clickTool("btnNoteSplit", ClipEditorGlobal::SplitNote);
    if (QTest::currentTestFailed())
        return;
    QTest::mouseMove(surface, firstScenePoint);
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier, firstScenePoint);
    QTRY_COMPARE(singingClip->notes().count(), 3);
    int splitId = -1;
    for (const auto *note : singingClip->notes()) {
        if (note->id() != firstId && note->id() != notes.last()->id())
            splitId = note->id();
    }
    QVERIFY(splitId >= 0);
    const auto *left = singingClip->findNoteById(firstId);
    const auto *right = singingClip->findNoteById(splitId);
    QVERIFY(left && right);
    QVERIFY(left->length() > 0 && right->length() > 0);
    QCOMPARE(left->localStart(), first.localStart);
    QCOMPARE(right->localStart(), left->localStart() + left->length());
    QCOMPARE(left->length() + right->length(), first.length);
    QCOMPARE(notes.last()->localStart(), second.localStart);
    QCOMPARE(notes.last()->length(), second.length);
    QCOMPARE(notes.last()->keyIndex(), second.keyIndex);
    QCOMPARE(runtime.documentVersion().revision, beforeTools.revision + 1);
    const auto afterSplit = TestSupport::projectSnapshot(*context->m_appModel);
    clickTool("btnNoteEraser", ClipEditorGlobal::EraseNote);
    if (QTest::currentTestFailed())
        return;
    const auto rightPoint = notePoint(splitId);
    QVERIFY(piano->contains(rightPoint));
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                      piano->mapToScene(rightPoint).toPoint());
    QTRY_VERIFY(!singingClip->findNoteById(splitId));
    QCOMPARE(singingClip->notes().count(), 2);
    QVERIFY(singingClip->findNoteById(firstId));
    clickTool("btnArrow", ClipEditorGlobal::Select);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion().revision, beforeTools.revision + 2);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), afterSplit);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::editorAutomationConfiguresTheVisibleWorkspaceWithoutEditingTheDocument() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto &runtime = *context->m_coreRuntime;
    auto &editor = runtime.facade();
    QVERIFY(runtime.windowId());
    QVERIFY(runtime.project().patchClipProperties(
        commandContext(),
        {.id = Automation::ClipId(singingClip->id()), .length = 38400, .clipLen = 38400}));
    const auto before = runtime.documentVersion();
    const Automation::GuiCommandContext gui{.windowId = *runtime.windowId(),
                                            .source = Automation::InvocationSource::PublicMcp};
    const Automation::GuiDocumentCommandContext document{.documentId = before.documentId,
                                                         .expectedRevision = before.revision,
                                                         .windowId = gui.windowId,
                                                         .source = gui.source};
    const auto quantize = appStatus->pianoRollQuantize.get();
    const auto quantizeEnabled = appStatus->pianoRollQuantizeEnabled.get();
    const auto trackFollowing = appStatus->trackAutoPageTurnEnabled.get();
    const auto pianoFollowing = appStatus->pianoRollAutoPageTurnEnabled.get();
    const auto restore = qScopeGuard([&] {
        appStatus->pianoRollQuantize = quantize;
        appStatus->pianoRollQuantizeEnabled = quantizeEnabled;
        appStatus->trackAutoPageTurnEnabled = trackFollowing;
        appStatus->pianoRollAutoPageTurnEnabled = pianoFollowing;
    });
    QVERIFY(editor.setActiveClip(document, Automation::ClipId(singingClip->id())));
    const auto model = TestSupport::projectSnapshot(*appModel);
    historyManager->reset();
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::TrackPanel));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::TrackPanel);
    const auto originalView = window.captureEditorViewState();
    QVERIFY(editor.setPanelVisibility(gui, true, false));
    QVERIFY(!window.captureEditorViewState().layout.bottomPanelVisible);
    QVERIFY(editor.showRegion(gui, EditorViewGlobal::Region::Parameters));
    QVERIFY(editor.setParameterForeground(document, ParamInfo::Gender));
    QVERIFY(editor.setParameterBackground(document, ParamInfo::Breathiness));
    QVERIFY(editor.swapParameters(document));
    QCOMPARE(window.captureEditorViewState().parameters.foreground, ParamInfo::Breathiness);
    QCOMPARE(window.captureEditorViewState().parameters.background, ParamInfo::Gender);
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Shape));
    QVERIFY(editor.setParameterValueViewport(document, {.centerRatio = 0.6, .verticalScale = 2}));
    QTRY_COMPARE(window.captureEditorViewState().parameters.editMode,
                 EditorViewGlobal::ParameterEditMode::Shape);
    QTRY_COMPARE(window.captureEditorViewState().parameters.verticalScale, 2.0);
    QVERIFY(std::abs(window.captureEditorViewState().parameters.centerRatio - 0.6) < 0.01);
    QVERIFY(editor.showRegion(gui, EditorViewGlobal::Region::PianoRoll));
    QVERIFY(editor.setClipEditorTimeViewport(gui, {.centerTick = 1440, .horizontalScale = 2}));
    QVERIFY(editor.setPianoRollPitchViewport(gui, {.centerKeyIndex = 64, .verticalScale = 1.5}));
    QTRY_COMPARE(window.captureEditorViewState().pianoRoll.horizontalScale, 2.0);
    QCOMPARE(window.captureEditorViewState().pianoRoll.verticalScale, 1.5);
    QVERIFY(std::abs(window.captureEditorViewState().pianoRoll.centerTick - 1440) < 8);
    QVERIFY(std::abs(window.captureEditorViewState().pianoRoll.centerKeyIndex - 64) < 0.1);
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::Parameters));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::Parameters);
    const auto focusedParameters = window.captureEditorViewState();
    QVERIFY(editor.setPanelVisibility(gui, true, false));
    QVERIFY(!window.captureEditorViewState().layout.bottomPanelVisible);
    QVERIFY(editor.restoreView(gui, focusedParameters));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::Parameters);
    QVERIFY(window.captureEditorViewState().layout.bottomPanelVisible);
    QCOMPARE(window.captureEditorViewState().parameters, focusedParameters.parameters);
    QVERIFY(editor.setPanelVisibility(gui, true, false));
    QVERIFY(!window.captureEditorViewState().layout.bottomPanelVisible);
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::PianoRoll));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::PianoRoll);
    const auto pianoLayout = window.captureEditorViewState().layout;
    QVERIFY(pianoLayout.bottomPanelVisible && pianoLayout.pianoRollVisible);
    QCOMPARE(pianoLayout.bottomPanelPageId, QStringLiteral("ClipEditor"));
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editor.setPianoRollQuantize(gui, 8, true));
    QCOMPARE(appStatus->pianoRollQuantize.get(), 8);
    QVERIFY(appStatus->pianoRollQuantizeEnabled);
    QVERIFY(editor.setAutoPageTurn(gui, Automation::EditorAutoPageTarget::TrackPanel, false));
    QVERIFY(editor.setAutoPageTurn(gui, Automation::EditorAutoPageTarget::PianoRoll, false));
    QVERIFY(!appStatus->trackAutoPageTurnEnabled && !appStatus->pianoRollAutoPageTurnEnabled);
    QVERIFY(editor.setPanelVisibility(gui, false, true));
    QVERIFY(!window.captureEditorViewState().layout.trackPanelVisible);
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::TrackPanel));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::TrackPanel);
    QVERIFY(window.captureEditorViewState().layout.trackPanelVisible);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editor.setTrackPanelViewport(gui, {.centerTick = 1920, .horizontalScale = 1.5}));
    QTRY_COMPARE(window.captureEditorViewState().trackPanel.horizontalScale, 1.5);
    const auto state = editor.getEditorState(before.documentId, gui.windowId);
    QVERIFY(state && state.get().view);
    QCOMPARE(state.get().view->parameters, window.captureEditorViewState().parameters);
    QCOMPARE(state.get().selection.activeClipId,
             std::optional(Automation::ClipId(singingClip->id())));
    auto *canvas = TestSupport::pianoCanvas(window);
    QTRY_VERIFY(canvas && canvas->isVisible());
    auto *parameterPanel = window.findChild<ParamEditorView *>();
    QVERIFY(parameterPanel);
    auto *parameterView = parameterPanel->graphicsView();
    auto *parameterCanvas = parameterView->canvasItem();
    QTRY_VERIFY(parameterCanvas && parameterCanvas->isVisible());
    auto *parameterInput = parameterCanvas->window();
    QVERIFY(parameterInput && parameterInput->isVisible());
    const auto valueViewport = window.captureEditorViewState().parameters;
    ulong wheelTimestamp = 1;
    for (const auto modifier : {Qt::ControlModifier, Qt::ShiftModifier}) {
        const auto scale = canvas->scaleX();
        const auto startTick = canvas->startTick();
        const auto position = parameterCanvas->boundingRect().center();
        QWheelEvent wheel(parameterCanvas->mapToScene(position),
                          parameterCanvas->mapToGlobal(position),
                          QPoint(0, modifier == Qt::ControlModifier ? 40 : -80), {},
                          Qt::NoButton, modifier, Qt::ScrollUpdate, false);
        wheel.setTimestamp(wheelTimestamp++);
        QApplication::sendEvent(parameterInput, &wheel);
        if (modifier == Qt::ControlModifier) {
            QTRY_VERIFY(canvas->scaleX() > scale);
        } else {
            QTRY_VERIFY(canvas->startTick() > startTick);
            QCOMPARE(canvas->scaleX(), scale);
        }
        QTRY_COMPARE(parameterCanvas->scaleX(), canvas->scaleX());
        QTRY_VERIFY(std::abs(parameterCanvas->startTick() - canvas->startTick()) < 8);
        const auto currentValues = window.captureEditorViewState().parameters;
        QCOMPARE(currentValues.centerRatio, valueViewport.centerRatio);
        QCOMPARE(currentValues.verticalScale, valueViewport.verticalScale);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
        QVERIFY(!historyManager->canUndo());
    }
    QVERIFY(editor.setClipEditorTimeViewport(gui, {.centerTick = 1440, .horizontalScale = 2}));
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Draw));
    auto *foreground = parameterCanvas->foregroundLayer();
    QVERIFY(foreground);
    const auto initial = parameterCanvas->boundingRect().center() - QPointF(40, 0);
    const auto final = initial + QPointF(80, -20);
    QVERIFY(parameterCanvas->contains(initial) && parameterCanvas->contains(final));
    const auto press = parameterCanvas->mapToScene(initial).toPoint();
    const auto release = parameterCanvas->mapToScene(final).toPoint();
    QSignalSpy started(foreground, &ParamCurveModel::editStarted);
    QSignalSpy committed(foreground, &ParamCurveModel::editCommitted);
    bool pressed = true;
    const auto releaseInput = qScopeGuard([&] {
        if (pressed) {
            QTest::keyClick(parameterInput, Qt::Key_Escape);
            QTest::mouseRelease(parameterInput, Qt::LeftButton, Qt::NoModifier, release);
        }
    });
    QTest::mousePress(parameterInput, Qt::LeftButton, Qt::NoModifier, press);
    QMouseEvent move(QEvent::MouseMove, QPointF(release),
                     QPointF(parameterInput->mapToGlobal(release)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(parameterInput, &move);
    QTRY_COMPARE(started.count(), 1);
    QTRY_COMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::Param);
    QTRY_VERIFY(!foreground->editedCurves().isEmpty());
    const auto drawingState = window.captureEditorViewState().parameters;
    const auto rejected =
        editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Shape);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::Busy);
    QCOMPARE(window.captureEditorViewState().parameters, drawingState);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QTest::keyClick(parameterInput, Qt::Key_Escape);
    QTest::mouseRelease(parameterInput, Qt::LeftButton, Qt::NoModifier, release);
    pressed = false;
    QTRY_COMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
    QTRY_VERIFY(foreground->editedCurves().isEmpty());
    QCOMPARE(committed.count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Shape));
    QCOMPARE(window.captureEditorViewState().parameters.editMode,
             EditorViewGlobal::ParameterEditMode::Shape);
    const auto previousPlayback = runtime.playback().getPlayback(before.documentId);
    QVERIFY(previousPlayback);
    const auto restorePlayback = qScopeGuard([&] {
        QVERIFY(runtime.playback().setPosition(commandContext(), previousPlayback.get().position));
        QVERIFY(runtime.playback().setLastPosition(commandContext(),
                                                   previousPlayback.get().lastPosition));
    });
    const auto initialStart = canvas->startTick();
    const auto initialEnd = canvas->endTick();
    const auto span = initialEnd - initialStart;
    QVERIFY(std::isfinite(span) && span > 0);
    QVERIFY(runtime.playback().seek(commandContext(), initialEnd + span * 2));
    QCOMPARE(canvas->startTick(), initialStart);
    QVERIFY(editor.setAutoPageTurn(gui, Automation::EditorAutoPageTarget::PianoRoll, true));
    const auto distantTick = initialEnd + span * 3;
    QVERIFY(runtime.playback().seek(commandContext(), distantTick));
    QTRY_VERIFY(std::abs(canvas->startTick() - distantTick) < 8);
    const auto pageEnd = canvas->endTick();
    const auto nextPageTick = pageEnd + span * 0.25;
    QVERIFY(runtime.playback().seek(commandContext(), nextPageTick));
    QTRY_VERIFY(std::abs(canvas->startTick() - pageEnd) < 8);
    QVERIFY(canvas->startTick() <= nextPageTick && canvas->endTick() >= nextPageTick);
    const auto backwardTick = std::max(0.0, initialStart + span * 0.5);
    QVERIFY(runtime.playback().seek(commandContext(), backwardTick));
    QTRY_VERIFY(std::abs(canvas->startTick() - backwardTick) < 8);
    QVERIFY(editor.restoreView(gui, originalView));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::TrackPanel);
    QCOMPARE(window.captureEditorViewState().layout, originalView.layout);
    QCOMPARE(window.captureEditorViewState().parameters.foreground,
             originalView.parameters.foreground);
    QCOMPARE(window.captureEditorViewState().parameters.background,
             originalView.parameters.background);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), model);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackEditInputsFollowTheFocusedPanelAndUndo_data() {
    QTest::addColumn<bool>("useMenu");
    QTest::newRow("keyboard") << false;
    QTest::newRow("main-menu") << true;
}

void ApplicationGuiTests::trackEditInputsFollowTheFocusedPanelAndUndo() {
    QFETCH(bool, useMenu);
    auto &runtime = *context->m_coreRuntime;
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(
        runtime.project().insertTrack(commandContext(), context->m_appModel->tracks().size(), {}));
    const auto previousTrackIndex = context->m_appModel->tracks().size() - 1;
    trackController->setSelectedTrackIndex(previousTrackIndex);
    QCOMPARE(appStatus->selectedTrackIndex.get(), previousTrackIndex);
    const auto previousClipId = (*context->m_appModel->tracks().first()->clips().begin())->id();
    trackController->setSelectedClips({previousClipId});
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{previousClipId});
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    QCOMPARE(appStatus->selectedTrackIndex.get(), -1);
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *trackWorkspace = &window;
    QVERIFY(trackWorkspace);
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::TrackPanel));
    auto *track = context->m_appModel->findTrackById(trackId.value());
    QVERIFY(track);
    const auto originalId = singingClip->id();
    const auto originalLength = singingClip->length();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto before = runtime.documentVersion();
    const auto invoke = [&](QKeySequence::StandardKey command, const char *menuText) {
        QTRY_COMPARE(QGuiApplication::focusWindow(), trackWorkspace);
        QTRY_VERIFY(trackWorkspace->tracksHaveFocus());
        if (useMenu)
            clickMainMenuAction(window, menuText);
        else
            QTest::keySequence(trackWorkspace, QKeySequence(command));
    };
    invoke(QKeySequence::SelectAll, "Select &all");
    QCOMPARE(appStatus->selectedClips.get(), QList<int>{originalId});
    QApplication::clipboard()->clear();
    invoke(QKeySequence::Copy, "&Copy");
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.playback().setPosition(commandContext(), 4800));
    invoke(QKeySequence::Paste, "&Paste");
    QCOMPARE(track->clips().count(), 2);
    Clip *pasted = nullptr;
    for (auto *candidate : track->clips()) {
        if (candidate->id() != originalId)
            pasted = candidate;
    }
    QVERIFY(pasted);
    QCOMPARE(pasted->start(), 4800);
    QCOMPARE(pasted->length(), originalLength);
    const auto afterPaste = runtime.documentVersion();
    QCOMPARE(afterPaste.revision, before.revision + 1);
    invoke(QKeySequence::SelectAll, "Select &all");
    QCOMPARE(appStatus->selectedClips.get().size(), 2);
    invoke(QKeySequence::Cut, "Cu&t");
    QCOMPARE(track->clips().count(), 0);
    QCOMPARE(runtime.documentVersion().revision, afterPaste.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(track->clips().count(), 2);
    invoke(QKeySequence::SelectAll, "Select &all");
    const auto beforeDelete = runtime.documentVersion();
    invoke(QKeySequence::Delete, "&Delete");
    QCOMPARE(track->clips().count(), 0);
    QCOMPARE(runtime.documentVersion().revision, beforeDelete.revision + 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(track->clips().count(), 2);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::parameterDeleteMenuFollowsTheFocusedPanelAndUndo_data() {
    QTest::addColumn<bool>("speakerMix");
    QTest::newRow("parameter-anchor") << false;
    QTest::newRow("speaker-mix-keyframe") << true;
}

void ApplicationGuiTests::parameterDeleteMenuFollowsTheFocusedPanelAndUndo() {
    QFETCH(bool, speakerMix);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto &runtime = *context->m_coreRuntime;
    Automation::CurveDraftDto draft;
    draft.type = Automation::CurveDraftDto::Type::Anchor;
    draft.nodes = {
        {.position = 240,  .value = 300},
        {.position = 960,  .value = 500},
        {.position = 1920, .value = 700}
    };
    QVERIFY(runtime.parameters().replaceParameter(commandContext(),
                                                  Automation::ClipId(singingClip->id()),
                                                  ParamInfo::MouthOpening, Param::Edited, {draft}));
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    const SingerInfo singer({QStringLiteral("mix"), QStringLiteral("gui"), QVersionNumber(1, 0)},
                            QStringLiteral("Mix"), {bright, warm});
    SpeakerMixModel::SpeakerMixData mixDraft;
    mixDraft.mode = SpeakerMixModel::SingerSourceMode::DynamicMix;
    mixDraft.sources = {{bright}, {warm}};
    mixDraft.fixedWeights = {0.5};
    mixDraft.dynamicKeyframes = {
        {240,  {0.5} },
        {960,  {0.25}},
        {1920, {0.75}}
    };
    QVERIFY(runtime.parameters().applyClipSpeakerMix(
        commandContext(), Automation::ClipId(singingClip->id()), singer, bright, mixDraft));
    auto &editor = runtime.facade();
    QVERIFY(runtime.windowId());
    const auto version = runtime.documentVersion();
    const Automation::GuiCommandContext gui{.windowId = *runtime.windowId(),
                                            .source = Automation::InvocationSource::PublicMcp};
    const Automation::GuiDocumentCommandContext document{.documentId = version.documentId,
                                                         .expectedRevision = version.revision,
                                                         .windowId = gui.windowId,
                                                         .source = gui.source};
    QVERIFY(editor.setActiveClip(document, Automation::ClipId(singingClip->id())));
    QVERIFY(editor.showRegion(gui, EditorViewGlobal::Region::Parameters));
    QVERIFY(editor.setParameterForeground(document, ParamInfo::MouthOpening));
    QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Draw));
    QVERIFY(editor.setParameterValueViewport(document, {.centerRatio = 0.5, .verticalScale = 1}));
    QVERIFY(editor.setClipEditorTimeViewport(gui, {.centerTick = 1440, .horizontalScale = 1}));
    auto *panel = window.findChild<ParamEditorView *>();
    QVERIFY(panel);
    auto *graphics = panel->graphicsView();
    auto *parameterCanvas = graphics->canvasItem();
    QTRY_VERIFY(parameterCanvas && parameterCanvas->isVisible());
    auto *surface = parameterCanvas->window();
    QVERIFY(surface && surface->isVisible());
    auto *foreground = graphics->foregroundLayer();
    QVERIFY(foreground);
    if (speakerMix)
        QVERIFY(editor.setParameterForeground(document, ParamInfo::SpeakerMix));
    else
        QVERIFY(editor.setParameterEditMode(document, EditorViewGlobal::ParameterEditMode::Anchor));
    QVERIFY(editor.focusRegion(gui, EditorViewGlobal::Region::Parameters));
    QTRY_COMPARE(window.captureEditorViewState().layout.focusedRegion,
                 EditorViewGlobal::Region::Parameters);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto original = TestSupport::projectSnapshot(*context->m_appModel);
    const auto before = runtime.documentVersion();
    const auto originalMix = singingClip->speakerMixData();
    const auto curve = [&] {
        return dynamic_cast<const AnchorCurve *>(
            singingClip->params.getParamByName(ParamInfo::MouthOpening)
                ->curves(Param::Edited)
                .value(0));
    };
    QVERIFY(curve());
    const auto originalCurveId = curve()->id();
    const auto originalNodes = curve()->nodes().toList();
    QCOMPARE(originalNodes.size(), 3);
    QList<int> originalNodeIds;
    for (const auto *node : originalNodes)
        originalNodeIds.append(node->id());
    const auto firstNodeId = originalNodes.first()->id();
    const auto lastNodeId = originalNodes.last()->id();
    auto *mix = graphics->speakerMixView();
    QVERIFY(mix);
    const auto visible = graphics->visibleRect();
    const auto ratio =
        (960 - graphics->startTick()) / (graphics->endTick() - graphics->startTick());
    const auto y =
        speakerMix ? mix->mapToItem(parameterCanvas, QPointF(0, mix->height() * 0.9)).y()
                   : foreground->sceneYForValue(500) - visible.top();
    const QPointF position(ratio * visible.width(), y);
    QVERIFY(parameterCanvas->contains(position));
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier,
                      parameterCanvas->mapToScene(position).toPoint());
    if (speakerMix)
        QCOMPARE(mix->selectedKeyframeIndex(), 1);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QVERIFY(!historyManager->canUndo());
    auto *bar = window.menuView();
    QVERIFY(bar);
    QAction *remove = nullptr;
    for (auto *entry : bar->actions()) {
        if (auto *menu = QuickMenu::fromAction(entry)) {
            for (auto *action : menu->actions()) {
                if (action->shortcut() == QKeySequence(QKeySequence::Delete))
                    remove = action;
            }
        }
    }
    QVERIFY(remove && remove->isEnabled());
    QSignalSpy removed(remove, &QAction::triggered);
    QTRY_COMPARE(QGuiApplication::focusWindow(), surface);
    QTRY_VERIFY(panel->hasEditorFocus());
    clickMainMenuAction(window, "&Delete");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(removed.size(), 1);
    QTRY_COMPARE(runtime.documentVersion().revision, before.revision + 1);
    auto expectedMix = originalMix;
    if (speakerMix)
        expectedMix.dynamicKeyframes.removeAt(1);
    QCOMPARE(singingClip->speakerMixData(), expectedMix);
    QCOMPARE(mix->committedMixData(), expectedMix);
    QCOMPARE(mix->workingMixData(), expectedMix);
    QVERIFY(curve());
    QCOMPARE(curve()->id(), originalCurveId);
    const auto remaining = curve()->nodes().toList();
    QCOMPARE(remaining.size(), speakerMix ? 3 : 2);
    QCOMPARE(remaining.first()->id(), firstNodeId);
    QCOMPARE(remaining.last()->id(), lastNodeId);
    QCOMPARE(remaining.first()->pos(), 240);
    QCOMPARE(remaining.first()->value(), 300);
    QCOMPARE(remaining.last()->pos(), 1920);
    QCOMPARE(remaining.last()->value(), 700);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), original);
    QCOMPARE(singingClip->speakerMixData(), originalMix);
    QCOMPARE(mix->committedMixData(), originalMix);
    QCOMPARE(mix->workingMixData(), originalMix);
    QVERIFY(curve());
    QCOMPARE(curve()->id(), originalCurveId);
    QList<int> restoredNodeIds;
    for (const auto *node : curve()->nodes())
        restoredNodeIds.append(node->id());
    QCOMPARE(restoredNodeIds, originalNodeIds);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::undoShortcutRevealsTheTrackEditBeforeChangingIt_data() {
    QTest::addColumn<bool>("hiddenPanel");
    QTest::addColumn<bool>("removedClip");
    QTest::newRow("offscreen-clip") << false << false;
    QTest::newRow("hidden-track-panel") << true << false;
    QTest::newRow("deleted-long-clip") << false << true;
}

void ApplicationGuiTests::undoShortcutRevealsTheTrackEditBeforeChangingIt() {
    QFETCH(bool, hiddenPanel);
    QFETCH(bool, removedClip);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *tracks = window.findChild<TrackEditorView *>();
    auto *canvas = window.findChild<TrackCanvasItem *>();
    auto *editor = window.findChild<ClipEditorView *>();
    QVERIFY(tracks && canvas && editor);
    editor->onActiveClipChanged(singingClip->id());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *piano = TestSupport::pianoCanvas(*editor);
    QTRY_VERIFY(editor->hasActiveSingingClip() && piano && piano->isVisible());
    QVERIFY(window.setTrackPanelScale(1.0, 1.0));
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    auto &runtime = *context->m_coreRuntime;
    const auto clipId = Automation::ClipId(singingClip->id());
    if (removedClip) {
        QVERIFY(runtime.project().patchClipProperties(
            commandContext(), {.id = clipId, .start = 24000, .length = 38400, .clipLen = 38400}));
    }
    historyManager->reset();
    const auto beforeEdit = TestSupport::projectSnapshot(*context->m_appModel);
    if (removedClip) {
        QVERIFY(runtime.project().removeClips(commandContext(), {clipId}));
        QVERIFY(!context->m_appModel->findClipById(clipId.value()));
        QVERIFY(!TestSupport::trackClip(*tracks, clipId.value()));
        QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::TrackPanel));
    } else {
        QVERIFY(runtime.project().moveClips(commandContext(), {
                                                                  {clipId, trackId, 24000}
        }));
    }
    const auto edited = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry && entry->focusTransition());
    const auto focus = *entry->focusTransition();
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    if (hiddenPanel)
        QVERIFY(window.setEditorPanelVisibility(false, true));
    QTRY_COMPARE(window.focusVisibility(focus.after),
                 hiddenPanel ? HistoryFocusVisibility::ContextSwitchRequired
                             : HistoryFocusVisibility::ScrollRequired);
    const auto beforeUndo = runtime.documentVersion();
    QVERIFY(runtime.windowId());
    auto *menuBar = window.menuView();
    QVERIFY(menuBar);
    QAction *undoAction = nullptr;
    for (auto *menuAction : menuBar->actions()) {
        if (auto *menu = QuickMenu::fromAction(menuAction)) {
            for (auto *action : menu->actions()) {
                if (action->shortcut() == QKeySequence(QStringLiteral("Ctrl+Z")))
                    undoAction = action;
            }
        }
    }
    QVERIFY(undoAction && undoAction->isEnabled());
    QSignalSpy undoTriggered(undoAction, &QAction::triggered);
    QSignalSpy navigation(undoRedoController, &UndoRedoController::focusNavigationRequested);
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    QTest::keySequence(&window, QKeySequence(QStringLiteral("Ctrl+Z")));
    QCOMPARE(undoTriggered.size(), 1);
    QCOMPARE(singingClip->start(), 24000);
    QTRY_COMPARE(navigation.size(), 1);
    QVERIFY(!appStatus->trackPanelCollapsed);
    QCOMPARE(singingClip->start(), 24000);
    QCOMPARE(runtime.documentVersion(), beforeUndo);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), edited);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    auto item = TestSupport::trackClip(*tracks, singingClip->id());
    if (removedClip) {
        QVERIFY(!item && !context->m_appModel->findClipById(clipId.value()));
        QVERIFY(canvas->startTick() <= focus.after.tickStart);
        QVERIFY(canvas->endTick() >= focus.after.tickEnd);
    } else {
        QVERIFY(item);
        QVERIFY(canvas->logicalVisibleRect().contains(item->sceneBounds()));
    }
    auto *workspace = &window;
    QTRY_COMPARE(QGuiApplication::focusWindow(), workspace);
    QTRY_VERIFY(workspace->tracksHaveFocus());
    QTest::keySequence(workspace, QKeySequence(QStringLiteral("Ctrl+Z")));
    QTRY_VERIFY(context->m_appModel->findClipById(clipId.value()) == singingClip);
    QCOMPARE(singingClip->start(), removedClip ? 24000 : 0);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeEdit);
    QCOMPARE(navigation.size(), 1);
    QCOMPARE(runtime.documentVersion().revision, beforeUndo.revision + 1);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(historyManager->canRedo());
    QTRY_COMPARE(window.focusVisibility(focus.before), HistoryFocusVisibility::Visible);
    QTRY_VERIFY(TestSupport::trackClip(*tracks, clipId.value()));
    const auto restoredItem = TestSupport::trackClip(*tracks, clipId.value());
    QVERIFY(canvas->logicalVisibleRect().contains(restoredItem->sceneBounds()));
    QTRY_COMPARE(QGuiApplication::focusWindow(), workspace);
    QTest::keySequence(workspace, QKeySequence(QStringLiteral("Ctrl+Y")));
    QTRY_COMPARE(TestSupport::projectSnapshot(*context->m_appModel), edited);
    QCOMPARE(context->m_appModel->findClipById(clipId.value()) == nullptr, removedClip);
    QCOMPARE(singingClip->start(), 24000);
    QCOMPARE(navigation.size(), 1);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    QVERIFY(historyManager->canUndo());
    QVERIFY(!historyManager->canRedo());
}

void ApplicationGuiTests::undoShortcutRevealsThePianoEditBeforeChangingIt_data() {
    QTest::addColumn<bool>("removesNote");
    QTest::addColumn<bool>("wideSelection");
    QTest::newRow("moved-note") << false << false;
    QTest::newRow("removed-note") << true << false;
    QTest::newRow("selection-exceeds-viewport") << false << true;
}

void ApplicationGuiTests::undoShortcutRevealsThePianoEditBeforeChangingIt() {
    QFETCH(bool, removesNote);
    QFETCH(bool, wideSelection);
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    Automation::NoteDraftDto draft;
    draft.localStart = 480;
    draft.length = 240;
    draft.keyIndex = removesNote ? 127 : 60;
    draft.lyric = QStringLiteral("la");
    const auto clipId = Automation::ClipId(singingClip->id());
    QVERIFY(runtime.project().moveClips(commandContext(), {
                                                              {clipId, trackId, 4800}
    }));
    QVERIFY(runtime.notes().insertNotes(commandContext(), clipId, {draft}));
    QCOMPARE(singingClip->notes().count(), 1);
    const auto noteId = (*singingClip->notes().begin())->id();
    QList<Automation::NoteId> editedIds{Automation::NoteId(noteId)};
    if (wideSelection) {
        auto companion = draft;
        companion.localStart = 2000;
        companion.length = 1600;
        companion.keyIndex = 58;
        const auto inserted = runtime.notes().insertNotes(commandContext(), clipId, {companion});
        QVERIFY(inserted);
        QCOMPARE(inserted.get().affectedObjects.size(), 1);
        QCOMPARE(singingClip->notes().count(), 2);
        editedIds.append(Automation::NoteId(inserted.get().affectedObjects.first().value));
    }
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *editor = window.findChild<ClipEditorView *>();
    QVERIFY(editor);
    editor->onActiveClipChanged(singingClip->id());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *pianoView = editor->findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoView);
    auto *piano = pianoView;
    QTRY_VERIFY(editor->hasActiveSingingClip() && piano && piano->isVisible());
    QVERIFY(window.setPianoRollScale(1.0, 1.0));
    QVERIFY(window.centerPianoRollAt(1920, 60));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto originalContent = TestSupport::projectSnapshot(*context->m_appModel);
    if (removesNote) {
        QVERIFY(
            runtime.notes().removeNotes(commandContext(), clipId, {Automation::NoteId(noteId)}));
    } else {
        QVERIFY(runtime.notes().moveNotes(commandContext(), clipId, editedIds, 0, 67));
    }
    const auto editedContent = TestSupport::projectSnapshot(*context->m_appModel);
    const auto hasEditedState = [&] {
        const auto *current = singingClip->findNoteById(noteId);
        return removesNote ? current == nullptr : current && current->keyIndex() == 127;
    };
    const auto *entry = historyManager->nextUndoEntry();
    QVERIFY(entry && entry->focusTransition());
    const auto focus = *entry->focusTransition();
    if (wideSelection)
        QVERIFY(window.setPianoRollScale(5.0, 8.0));
    QVERIFY(window.centerPianoRollAt(1920, 60));
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::ScrollRequired);
    const auto viewportBeforeReveal = window.captureEditorViewState().pianoRoll;
    const auto beforeUndo = runtime.documentVersion();
    QSignalSpy navigation(undoRedoController, &UndoRedoController::focusNavigationRequested);
    auto *input = piano->window();
    QVERIFY(input);
    QTRY_COMPARE(QGuiApplication::focusWindow(), input);
    QVERIFY(hasEditedState());
    QTest::keySequence(input, QKeySequence(QStringLiteral("Ctrl+Z")));
    QVERIFY(hasEditedState());
    QTRY_COMPARE(navigation.size(), 1);
    QCOMPARE(runtime.documentVersion(), beforeUndo);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), editedContent);
    QCOMPARE(historyManager->nextUndoEntry(), entry);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    if (wideSelection) {
        const auto revealed = window.captureEditorViewState().pianoRoll;
        QVERIFY(revealed.horizontalScale < viewportBeforeReveal.horizontalScale);
        QVERIFY(revealed.verticalScale < viewportBeforeReveal.verticalScale);
        QCOMPARE(singingClip->findNoteById(editedIds.last().value())->keyIndex(), 125);
    }
    QTRY_COMPARE(QGuiApplication::focusWindow(), input);
    QTRY_VERIFY(piano->hasActiveFocus());
    QTest::keySequence(input, QKeySequence(QStringLiteral("Ctrl+Z")));
    QTRY_VERIFY(singingClip->findNoteById(noteId) &&
                singingClip->findNoteById(noteId)->keyIndex() == draft.keyIndex);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalContent);
    QCOMPARE(navigation.size(), 1);
    QVERIFY(!historyManager->canUndo());
    QTRY_COMPARE(window.focusVisibility(focus.before), HistoryFocusVisibility::Visible);
    QTRY_COMPARE(QGuiApplication::focusWindow(), input);
    QTest::keySequence(input, QKeySequence(QStringLiteral("Ctrl+Y")));
    QTRY_VERIFY(hasEditedState());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), editedContent);
    QCOMPARE(navigation.size(), 1);
    QTRY_COMPARE(window.focusVisibility(focus.after), HistoryFocusVisibility::Visible);
    QVERIFY(!historyManager->canRedo());
}

void ApplicationGuiTests::recentProjectsMenuRemovesMissingFilesAndClearsTheList() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto existing = directory.filePath(QStringLiteral("recent.dspx"));
    const auto missing = directory.filePath(QStringLiteral("removed.dspx"));
    createDroppedProject(existing);
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, original.get().general)); });
    QVERIFY(runtime.settings().clearRecentProjectFiles({}));
    QVERIFY(runtime.settings().addRecentProjectFile({}, existing));
    QVERIFY(runtime.settings().addRecentProjectFile({}, missing));
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto *bar = host.window->menuView();
    QVERIFY(bar);
    QuickMenu *file = nullptr;
    QuickMenu *recent = nullptr;
    for (auto *action : bar->actions()) {
        auto *parent = QuickMenu::fromAction(action);
        if (!parent)
            continue;
        for (auto *entry : parent->actions()) {
            if (auto *submenu = QuickMenu::fromAction(entry); submenu &&
                submenu->title() ==
                    QCoreApplication::translate("MainMenuViewPrivate", "Recent Projects")) {
                file = parent;
                recent = submenu;
            }
        }
    }
    QVERIFY(file && recent);
    const auto openRecent = [&] {
        openMainMenu(*bar, *file);
        if (!QTest::currentTestFailed())
            clickMenuRow(*bar, *file, *recent->menuAction());
    };
    const auto clickRecent = [&](const QString &path) {
        openRecent();
        if (QTest::currentTestFailed())
            return;
        QAction *choice = nullptr;
        for (auto *action : recent->actions()) {
            if (action->data().toString() == path)
                choice = action;
        }
        QVERIFY(choice && choice->isEnabled());
        clickMenuRow(*bar, *recent, *choice);
    };
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    QSignalSpy changed(documentWorkflowController,
                       &DocumentWorkflowController::recentProjectFilesChanged);
    clickRecent(missing);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QCOMPARE(documentWorkflowController->recentProjectFiles(), QStringList{existing});
    QCOMPARE(changed.size(), 1);
    QVERIFY(!QApplication::activeModalWidget());
    clickRecent(existing);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!documentWorkflowController->busy());
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(existing).canonicalFilePath());
    QVERIFY(runtime.documentVersion().documentId != before.documentId);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
    const auto opened = runtime.documentVersion();
    changed.clear();
    openRecent();
    if (QTest::currentTestFailed())
        return;
    QAction *clear = nullptr;
    for (auto *action : recent->actions()) {
        if (action->text() ==
            QCoreApplication::translate("MainMenuViewPrivate", "Clear Recent Projects"))
            clear = action;
    }
    QVERIFY(clear && clear->isEnabled());
    clickMenuRow(*bar, *recent, *clear);
    QVERIFY(documentWorkflowController->recentProjectFiles().isEmpty());
    QCOMPARE(changed.size(), 1);
    QCOMPARE(runtime.documentVersion(), opened);
    openRecent();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!clear->isEnabled());
    QVERIFY(!recent->actions().first()->isEnabled());
    AppOptions stored;
    QVERIFY(stored.general()->recentProjectFiles.isEmpty());
}

void ApplicationGuiTests::titleFilePopupOpensProjectsAndRemovesOnlyRecentEntries() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto firstPath = directory.filePath(QStringLiteral("First project.dspx"));
    const auto folder = QStringLiteral("Projects with long paths/Nested archive/Additional copies"
                                       "/Another long title to elide");
    QVERIFY(QDir(directory.path()).mkpath(folder));
    const auto secondPath = directory.filePath(folder + QStringLiteral("/Second project.dspx"));
    createDroppedProject(firstPath);
    createDroppedProject(secondPath);
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restoreSettings =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    QVERIFY(runtime.settings().clearRecentProjectFiles({}));
    QVERIFY(runtime.settings().addRecentProjectFile({}, firstPath));
    QVERIFY(runtime.settings().addRecentProjectFile({}, secondPath));
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto *combo = host.window->titleBar()->titleComboBox();
    QVERIFY(combo);
    auto *popup = combo->popupWindow();
    QVERIFY(popup);
    auto *content = popup->rootObject();
    QVERIFY(content);
    auto *selector = combo->rootObject();
    QVERIFY(selector);
    auto *mainWindow = host.window.get();
    QVERIFY(mainWindow);
    const auto cleanupPopup = qScopeGuard([&] { popup->close(); });
    const auto click = [](QWindow *window, QQuickItem *item) {
        QVERIFY(window && item && item->isVisible() && item->isEnabled());
        QCOMPARE(item->window(), window);
        const auto point = TestSupport::quickCenter(item);
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
    };
    const auto openPopup = [&] {
        if (popup->isVisible()) {
            click(mainWindow, selector);
            QTRY_VERIFY(!popup->isVisible() && !popup->isExposed());
        }
        host.window->requestActivate();
        QTRY_VERIFY(host.window->isActive());
        click(mainWindow, selector);
        QTRY_VERIFY(popup->isVisible() && popup->isExposed());
        QCOMPARE(popup->transientParent(), mainWindow);
    };
    auto *list = content->findChild<QQuickItem *>("filePopupRecentList");
    QVERIFY(list);
    const auto recentItem = [list](const QString &path) -> QQuickItem * {
        for (auto *item : list->childItems()) {
            if (item->property("fullPath").toString() == path)
                return item;
        }
        return nullptr;
    };
    openPopup();
    if (QTest::currentTestFailed())
        return;
    const auto beforeOpen = runtime.documentVersion();
    QVERIFY(recentItem(firstPath));
    click(popup, recentItem(firstPath)->findChild<QQuickItem *>("openRecentProject"));
    QTRY_VERIFY(!documentWorkflowController->busy());
    QTRY_COMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
                 QFileInfo(firstPath).canonicalFilePath());
    QVERIFY(runtime.documentVersion().documentId != beforeOpen.documentId);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
    const auto opened = runtime.documentVersion();
    const auto openedModel = TestSupport::projectSnapshot(*context->m_appModel);
    for (const auto &path : {firstPath, secondPath}) {
        openPopup();
        if (QTest::currentTestFailed())
            return;
        auto *item = recentItem(path);
        QVERIFY(item);
        QCOMPARE(item->property("current").toBool(), path == firstPath);
        auto *pathLabel = item->findChild<QQuickItem *>("filePopupRecentPath");
        QVERIFY(pathLabel);
        QCOMPARE(pathLabel->property("text").toString(), path);
        if (path == secondPath) {
            QTRY_VERIFY(pathLabel->implicitWidth() > pathLabel->width());
            QVERIFY(pathLabel->clip());
            QCOMPARE(pathLabel->property("elide").toInt(), int(Qt::ElideNone));
        }
        auto *more = item->findChild<QQuickItem *>("filePopupMoreButton");
        QVERIFY(more);
        click(popup, more);
        auto *menu = content->findChild<QObject *>("filePopupMoreMenu");
        QVERIFY(menu);
        auto *remove = menu->findChild<QQuickItem *>("removeRecentProject");
        QVERIFY(remove);
        QQuickWindow *menuWindow = nullptr;
        QTRY_VERIFY(menu->property("opened").toBool() && (menuWindow = remove->window()) &&
                    menuWindow != popup && menuWindow->isExposed());
        QCOMPARE(menu->property("parent").value<QQuickItem *>(), more);
        QCOMPARE(menuWindow->transientParent(), popup);
        QTRY_COMPARE(remove->isEnabled(), path != firstPath);
        if (remove->isEnabled()) {
            click(menuWindow, remove);
            QTRY_VERIFY(!recentItem(secondPath));
        } else {
            QTest::keyClick(menuWindow, Qt::Key_Escape);
            QTRY_COMPARE(popup->activeFocusItem(), more);
        }
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(popup->isVisible());
        QCOMPARE(runtime.documentVersion(), opened);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), openedModel);
    }
    QCOMPARE(documentWorkflowController->recentProjectFiles(), QStringList{firstPath});
    QVERIFY(QFileInfo(secondPath).isFile());
    AppOptions stored;
    QCOMPARE(stored.general()->recentProjectFiles, QStringList{firstPath});
    click(mainWindow, selector);
    QTRY_VERIFY(!popup->isVisible());
    QTRY_VERIFY(host.window->isActive());
    auto *titleButton = selector->findChild<QQuickItem *>("projectTitleButton");
    QVERIFY(titleButton);
    titleButton->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(mainWindow, Qt::Key_Down);
    QTRY_VERIFY(popup->isVisible());
    auto *newProject = content->findChild<QQuickItem *>("newProject");
    QVERIFY(newProject);
    QTRY_COMPARE(popup->activeFocusItem(), newProject);
    QTest::keyClick(popup, Qt::Key_Escape);
    QTRY_VERIFY(!popup->isVisible());
    QTRY_VERIFY(host.window->isActive() && titleButton->hasActiveFocus());
    QTest::keyClick(mainWindow, Qt::Key_Down);
    QTRY_VERIFY(popup->isVisible());
    QTRY_COMPARE(popup->activeFocusItem(), newProject);
    QTest::keyClick(popup, Qt::Key_Return);
    QTRY_VERIFY(runtime.documentVersion().documentId != opened.documentId);
    QTRY_VERIFY(!documentWorkflowController->busy());
    QVERIFY(documentWorkflowController->projectPath().isEmpty());
    QVERIFY(!historyManager->canUndo());
    const auto created = runtime.documentVersion();
    const auto createdModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    bool sawPicker = false;
    QTimer dismiss;
    connect(&dismiss, &QTimer::timeout, host.window.get(), [&] {
        QPointer<QFileDialog> picker =
            qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        if (!picker)
            return;
        dismiss.stop();
        sawPicker = true;
        const auto close = qScopeGuard([&] {
            if (picker)
                picker->reject();
        });
        QCOMPARE(picker->acceptMode(), QFileDialog::AcceptOpen);
        auto *buttons = picker->findChild<QDialogButtonBox *>();
        QVERIFY(buttons);
        auto *cancel = buttons->button(QDialogButtonBox::Cancel);
        QVERIFY(cancel && cancel->isEnabled());
        QTest::mouseClick(cancel, Qt::LeftButton);
    });
    openPopup();
    if (QTest::currentTestFailed())
        return;
    dismiss.start(10);
    click(popup, content->findChild<QQuickItem *>("openProject"));
    QTRY_VERIFY(sawPicker);
    dismiss.stop();
    QTRY_VERIFY(!QApplication::activeModalWidget());
    QCOMPARE(runtime.documentVersion(), created);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), createdModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::failedProjectOpenPreservesTheDocumentAndRecovers() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("damaged.dspx"));
    QFile damaged(path);
    QVERIFY(damaged.open(QIODevice::WriteOnly));
    const QByteArray contents = "{\"version\":\"1.0.0\",\"content\":";
    QCOMPARE(damaged.write(contents), contents.size());
    damaged.close();
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Unsaved edit survives failed open");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));
    const auto before = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    const auto oldPath = documentWorkflowController->projectPath();
    int savePrompts = 0;
    int errors = 0;
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, host.window.get(), [&] {
        QPointer<QDialog> dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        Button *choice = nullptr;
        for (auto *button : dialog->findChildren<Button *>()) {
            if (button->text() == MainWindow::tr("Don't save"))
                choice = button;
        }
        if (!choice && !qobject_cast<MessageDialog *>(dialog))
            return;
        const auto closeOnFailure = qScopeGuard([&] {
            if (dialog && dialog->isVisible())
                dialog->reject();
        });
        if (!choice) {
            ++errors;
            QCOMPARE(runtime.documentVersion(), before);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
            auto *heading = ParameterInputs::find(*dialog, QStringLiteral("DialogTitleLabel"));
            QVERIFY(heading && heading->isVisible());
            QCOMPARE(heading->property("text").toString(),
                     QCoreApplication::translate("DspxLoadSession", "Failed to open project"));
            for (auto *button : dialog->findChildren<Button *>()) {
                if (button->text() == MainWindow::tr("OK"))
                    choice = button;
            }
        } else {
            ++savePrompts;
        }
        QVERIFY(choice);
        QTest::mouseClick(choice, Qt::LeftButton);
    });
    answer.start();
    dropFiles(*host.window, {QUrl::fromLocalFile(path)});
    QTRY_VERIFY_WITH_TIMEOUT(errors == 1 && !documentWorkflowController->busy(), 10000);
    QCOMPARE(savePrompts, 1);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QCOMPARE(documentWorkflowController->projectPath(), oldPath);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    QVERIFY(!historyManager->isOnSavePoint());
    QVERIFY(!documentWorkflowController->recentProjectFiles().contains(path));
    createDroppedProject(path);
    if (QTest::currentTestFailed())
        return;
    dropFiles(*host.window, {QUrl::fromLocalFile(path)});
    QTRY_VERIFY_WITH_TIMEOUT(!documentWorkflowController->busy(), 10000);
    answer.stop();
    QCOMPARE(errors, 1);
    QCOMPARE(savePrompts, 2);
    QVERIFY(runtime.documentVersion().documentId != before.documentId);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(path).canonicalFilePath());
    QVERIFY(historyManager->isOnSavePoint());
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::fileMenuOpensSavesAndExportsThroughThePicker() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto sourcePath = directory.filePath(QStringLiteral("打开工程.dspx"));
    const auto savedPath = directory.filePath(QStringLiteral("保存工程.dspx"));
    createDroppedProject(sourcePath);
    if (QTest::currentTestFailed())
        return;
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    QTRY_VERIFY(!documentWorkflowController->busy());
    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    const auto chooseFile = [&](const char *action, const QString &path, bool save, bool accept,
                                const char *submenu = nullptr) {
        const auto before = runtime.documentVersion();
        const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
        bool chosen = false;
        QTimer answer;
        answer.setInterval(10);
        connect(&answer, &QTimer::timeout, &window, [&] {
            QPointer<QFileDialog> picker =
                qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!picker)
                return;
            answer.stop();
            const auto close = qScopeGuard([&] {
                if (picker && picker->isVisible())
                    picker->reject();
            });
            QCOMPARE(picker->acceptMode(),
                     save ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
            auto *name = picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
            QVERIFY(name);
            QTest::mouseClick(name, Qt::LeftButton);
            QTRY_VERIFY(name->hasFocus());
            QTest::keySequence(name, QKeySequence::SelectAll);
            QApplication::clipboard()->setText(QDir::toNativeSeparators(path));
            QTest::keySequence(name, QKeySequence::Paste);
            QCOMPARE(runtime.documentVersion(), before);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
            if (accept) {
                auto *buttons = picker->findChild<QDialogButtonBox *>();
                QVERIFY(buttons);
                auto *button =
                    buttons->button(save ? QDialogButtonBox::Save : QDialogButtonBox::Open);
                QVERIFY(button && button->isEnabled());
                QTest::mouseClick(button, Qt::LeftButton);
            } else {
                QTest::keyClick(name, Qt::Key_Escape);
            }
            chosen = true;
        });
        answer.start();
        clickMainMenuAction(window, action, submenu);
        QTRY_VERIFY_WITH_TIMEOUT(chosen, 10000);
        answer.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!documentWorkflowController->busy(), 10000);
    };
    const auto initial = runtime.documentVersion();
    chooseFile("&Open...", sourcePath, false, false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(runtime.documentVersion(), initial);
    QVERIFY(documentWorkflowController->projectPath().isEmpty());
    chooseFile("&Open...", sourcePath, false, true);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
                 QFileInfo(sourcePath).canonicalFilePath());
    QVERIFY(runtime.documentVersion().documentId != initial.documentId);
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    auto *track = context->m_appModel->tracks().first();
    QCOMPARE(track->name(), QStringLiteral("Dropped track"));
    QVERIFY(historyManager->isOnSavePoint());
    QVERIFY(documentWorkflowController->recentProjectFiles().contains(
        documentWorkflowController->projectPath()));
    const auto document = runtime.documentVersion().documentId;
    QVERIFY(runtime.project().renameTrack(commandContext(), Automation::TrackId(track->id()),
                                          QStringLiteral("Saved from the menu")));
    const auto *edit = historyManager->nextUndoEntry();
    QVERIFY(edit);
    chooseFile("Save &as...", savedPath, true, false);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!QFileInfo::exists(savedPath));
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(sourcePath).canonicalFilePath());
    QCOMPARE(historyManager->nextUndoEntry(), edit);
    QVERIFY(!historyManager->isOnSavePoint());
    chooseFile("Save &as...", savedPath, true, true);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(QFileInfo(savedPath).isFile());
    QTRY_COMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
                 QFileInfo(savedPath).canonicalFilePath());
    QCOMPARE(runtime.documentVersion().documentId, document);
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(historyManager->nextUndoEntry(), edit);
    QVERIFY(documentWorkflowController->recentProjectFiles().contains(
        documentWorkflowController->projectPath()));
    QVERIFY(runtime.project().renameTrack(commandContext(), Automation::TrackId(track->id()),
                                          QStringLiteral("Saved again")));
    clickMainMenuAction(window, "&Save");
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(historyManager->isOnSavePoint());
    QVERIFY(!QApplication::activeModalWidget());
    DspxProjectConverter converter;
    AppModel loaded;
    QString error;
    QVERIFY2(converter.load(savedPath, &loaded, error, ImportMode::NewProject), qPrintable(error));
    QCOMPARE(loaded.tracks().size(), 1);
    QCOMPARE(loaded.tracks().first()->name(), QStringLiteral("Saved again"));
    AppModel original;
    QVERIFY2(converter.load(sourcePath, &original, error, ImportMode::NewProject),
             qPrintable(error));
    QCOMPARE(original.tracks().first()->name(), QStringLiteral("Dropped track"));
    QCOMPARE(runtime.documentVersion().documentId, document);

    const auto beforeExport = runtime.documentVersion();
    const auto modelBeforeExport = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undoBeforeExport = historyManager->nextUndoEntry();
    const auto midiPath = directory.filePath(QStringLiteral("导出.mid"));
    chooseFile("MIDI file...", midiPath, true, false, "Export");
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!QFileInfo::exists(midiPath));
    chooseFile("MIDI file...", midiPath, true, true, "Export");
    if (QTest::currentTestFailed())
        return;
    const auto midi = MidiFileParser::parse(midiPath);
    QVERIFY2(midi.valid, qPrintable(midi.errorMessage));
    size_t noteCount = 0;
    for (const auto &midiTrack : midi.mediate.tracks()) {
        for (const auto &note : midiTrack.notes) {
            ++noteCount;
            QCOMPARE(note.key, 64);
            QCOMPARE(note.length, 480);
        }
    }
    QCOMPARE(noteCount, size_t{1});
    clickMainMenuAction(window, "Audio file...", "Export");
    if (QTest::currentTestFailed())
        return;
    QPointer<AudioExportDialog> exportDialog =
        qobject_cast<AudioExportDialog *>(QApplication::activeModalWidget());
    QTRY_VERIFY(exportDialog && exportDialog->isVisible());
    auto *cancelExport = exportDialog->findChild<QPushButton *>("audioExportCancel");
    QVERIFY(cancelExport);
    QTest::mouseClick(cancelExport, Qt::LeftButton);
    QTRY_VERIFY(exportDialog.isNull());

    // The second entry opens the advanced dialog straight away.
    clickMainMenuAction(window, "Audio file (advanced export)...", "Export");
    if (QTest::currentTestFailed())
        return;
    exportDialog = qobject_cast<AudioExportDialog *>(QApplication::activeModalWidget());
    QTRY_VERIFY(exportDialog && exportDialog->isVisible());
    QVERIFY(exportDialog->advanced());
    QVERIFY(!exportDialog->values().value("presetNames").toStringList().isEmpty());
    cancelExport = exportDialog->findChild<QPushButton *>("audioExportCancel");
    QVERIFY(cancelExport);
    QTest::mouseClick(cancelExport, Qt::LeftButton);
    QTRY_VERIFY(exportDialog.isNull());
    QCOMPARE(runtime.documentVersion(), beforeExport);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), modelBeforeExport);
    QCOMPARE(historyManager->nextUndoEntry(), undoBeforeExport);
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
             QFileInfo(savedPath).canonicalFilePath());
}

void ApplicationGuiTests::closingTheMainWindowReleasesTheDefaultDialogParent() {
    QPointer<Dialog> ownedDialog;
    {
        MainWindow window;
        ownedDialog = new Dialog;
        QVERIFY(ownedDialog->windowHandle());
        QCOMPARE(ownedDialog->windowHandle()->transientParent(), &window);
    }
    QVERIFY(ownedDialog.isNull());
    Dialog independent;
    QVERIFY(!independent.parentWidget());
    independent.show();
    QTRY_VERIFY(independent.isVisible());
}

void ApplicationGuiTests::nativeWorkspaceRestoresTheSplitWhenItsEditorReturns() {
    QQuickView dock, floating;
    for (auto *window : {&dock, &floating}) {
        window->setResizeMode(QQuickView::SizeRootObjectToView);
        window->resize(480, 360);
        window->setSource(QUrl(QStringLiteral("qrc:/ui/EditorWorkspace.qml")));
        QCOMPARE(window->status(), QQuickView::Ready);
        window->rootObject()->setProperty("titleHeight", 40);
        window->rootObject()->setProperty("hasEditor", true);
    }
    dock.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dock));
    auto *main = dock.rootObject();
    main->setProperty("hasTracks", true);
    main->setProperty("minimumTrackHeight", 75);
    main->setProperty("minimumEditorHeight", 80);
    main->setProperty("preferredTrackHeight", 110);
    const auto pane = [](QQuickItem *workspace, const char *name) {
        return workspace->property(name).value<QQuickItem *>();
    };
    auto *tracks = pane(main, "trackPane");
    auto *editor = pane(main, "editorPane");
    auto *divider = pane(main, "divider");
    QVERIFY(tracks && editor && divider);
    QTRY_COMPARE(tracks->height(), 110.0);
    QCOMPARE(editor->position(), QPointF(6, 156));
    QCOMPARE(editor->size(), QSizeF(468, 198));
    QQuickItem editingSurface;
    editingSurface.setParentItem(editor);

    const auto pos = divider->mapToScene(divider->boundingRect().center()).toPoint();
    QTest::mousePress(&dock, Qt::LeftButton, {}, pos);
    QTRY_VERIFY(divider->property("pressed").toBool());
    QTest::mouseMove(&dock, pos + QPoint(0, 35));
    QTRY_COMPARE(tracks->height(), 145.0);
    QTest::mouseRelease(&dock, Qt::LeftButton, {}, pos + QPoint(0, 35));
    const auto settled = editor->position();

    floating.show();
    editingSurface.setParentItem(pane(floating.rootObject(), "editorPane"));
    main->setProperty("hasEditor", false);
    QCOMPARE(editingSurface.window(), &floating);
    QCOMPARE(tracks->height(), 314.0);
    QVERIFY(!divider->isVisible());
    QCOMPARE(editingSurface.parentItem()->position(), QPointF(6, 40));
    editingSurface.setParentItem(editor);
    main->setProperty("hasEditor", true);
    QCOMPARE(editingSurface.window(), &dock);
    QCOMPARE(editor->position(), settled);
    QVERIFY(divider->isVisible());
}

void ApplicationGuiTests::panelButtonsAndClipDoubleClickRestoreTheEditorView() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *bottom = window.findChild<BottomPanelView *>();
    auto *tracks = window.findChild<TrackCanvasItem *>();
    QVERIFY(bottom);
    QVERIFY(tracks);
    auto *workspace = &window;
    QVERIFY(workspace);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QTRY_VERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QVERIFY(window.setTrackPanelScale(1.5, 1.0));
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    QVERIFY(window.setPianoRollScale(1.5, 1.25));
    QVERIFY(window.centerPianoRollAt(1920, 62));
    QVERIFY(window.setParameterForeground(ParamInfo::MouthOpening));
    QVERIFY(window.setParameterBackground(ParamInfo::Breathiness));
    QVERIFY(window.setParameterEditMode(EditorViewGlobal::ParameterEditMode::Shape));
    QVERIFY(window.setParameterValueViewport(0.4, 2));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QCoreApplication::processEvents();
    const auto saved = window.captureEditorViewState();
    const auto sizes = workspace->panelSizes();
    QVERIFY(sizes.at(0) > 0 && sizes.at(1) > 0);
    auto &runtime = *context->m_coreRuntime;
    historyManager->reset();
    const auto before = runtime.documentVersion();
    clickPanelButton(*bottom, "btnPanelMaximize");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(workspace->panelSizes().at(0), 0);
    QVERIFY(appStatus->trackPanelCollapsed);
    QVERIFY(!appStatus->bottomPanelCollapsed);
    clickPanelButton(*bottom, "btnPanelMaximize");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(workspace->panelSizes(), sizes);
    clickPanelButton(*bottom, "btnPanelHide");
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(workspace->panelSizes().at(1), 0);
    QVERIFY(appStatus->bottomPanelCollapsed);
    auto *trackItem = tracks;
    auto *trackInput = tracks->window();
    QVERIFY(trackInput && trackItem);
    QCOMPARE(trackInput, workspace);
    const auto clipItem = trackItem->clipPresentation(singingClip->id());
    QVERIFY(clipItem);
    const auto visible = clipItem->viewportRect.intersected(trackItem->boundingRect());
    QVERIFY(!visible.isEmpty());
    const auto point = trackItem->mapToScene(visible.center()).toPoint();
    QTest::mouseDClick(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_VERIFY(!appStatus->bottomPanelCollapsed);
    QCOMPARE(bottom->currentPageId(), QStringLiteral("ClipEditor"));
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QVERIFY(window.setPianoRollScale(0.75, 1.0));
    QVERIFY(window.setParameterEditMode(EditorViewGlobal::ParameterEditMode::Draw));
    QVERIFY(window.restoreEditorViewState(saved));
    QCoreApplication::processEvents();
    const auto restored = window.captureEditorViewState();
    QCOMPARE(restored.layout, saved.layout);
    QCOMPARE(restored.parameters, saved.parameters);
    QCOMPARE(restored.pianoRoll.horizontalScale, saved.pianoRoll.horizontalScale);
    QCOMPARE(restored.pianoRoll.verticalScale, saved.pianoRoll.verticalScale);
    auto *piano = bottom->findChild<PianoRollCanvasItem *>();
    QVERIFY(piano);
    const auto tickPerPixel = (piano->endTick() - piano->startTick()) / piano->width();
    QVERIFY(qAbs(restored.pianoRoll.centerTick - saved.pianoRoll.centerTick) <= tickPerPixel);
    auto invalid = saved;
    invalid.layout.bottomPanelPageId = QStringLiteral("missing-page");
    QVERIFY(!window.restoreEditorViewState(invalid));
    QCOMPARE(window.captureEditorViewState(), restored);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::panelTabsKeepTheApplicationThemeAcrossWindows() {
    auto *theme = ThemeManager::instance();
    QVERIFY(theme);
    const auto previousTheme = theme->currentThemeId();
    const auto restoreTheme = qScopeGuard([&] { theme->applyTheme(previousTheme); });
    QVERIFY(theme->applyTheme(ThemeIds::defaultThemeId()));
    MainWindowFixture host(MainWindowFixture::MenuPlacement::PlatformDefault, false);
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *panel = window.findChild<BottomPanelView *>();
    QVERIFY(panel);
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *tabs = panel->titleBar();
    auto *header = tabs->quickContent();
    QVERIFY(header && header->isVisible());

    const auto themeFill = [theme](const QString &token) {
        QImage pixel(1, 1, QImage::Format_RGB32);
        pixel.fill(theme->semanticColor(QStringLiteral("surface.panel")));
        QPainter painter(&pixel);
        painter.fillRect(pixel.rect(), theme->semanticColor(token));
        painter.end();
        return pixel.pixelColor(0, 0);
    };
    const auto tabFill = [&](int index) -> QColor {
        auto *surface = header->window();
        if (!surface)
            return {};
        const auto frame = TestSupport::grabQuickItem(*surface, *header);
        const auto tab = tabs->tabRect(index);
        const auto pixel = (QPointF(tab.left() + 6, tab.center().y()) *
                            surface->effectiveDevicePixelRatio()).toPoint();
        return frame.rect().contains(pixel) ? frame.pixelColor(pixel) : QColor{};
    };
    const auto verifySelection = [&](int selected, const char *page) {
        QCOMPARE(panel->currentPageId(), QString::fromLatin1(page));
        QTRY_COMPARE(tabFill(selected), themeFill(QStringLiteral("selection.fill")));
        QTRY_COMPARE(tabFill(1 - selected), themeFill(QStringLiteral("accent.subtle")));
    };
    verifySelection(0, "ClipEditor");
    if (QTest::currentTestFailed())
        return;

    auto *strip = header->property("tabStrip").value<QQuickItem *>();
    QVERIFY(strip);
    auto *platformPalette = strip->property("palette").value<QObject *>();
    QVERIFY(platformPalette);
    // The platform can publish its palette after a document's application theme is installed.
    const QColor platformFill(QStringLiteral("#f0f0ef"));
    QVERIFY(platformPalette->setProperty("button", platformFill));
    QVERIFY(platformPalette->setProperty("highlight", platformFill));
    QCOMPARE(platformPalette->property("button").value<QColor>(), platformFill);
    verifySelection(0, "ClipEditor");
    if (QTest::currentTestFailed())
        return;

    clickPanelButton(*panel, "btnPanelDetach");
    QTRY_VERIFY(window.detachedPanelWindow() && window.detachedPanelWindow()->isVisible());
    auto *detached = window.detachedPanelWindow();
    const auto renderWindow = [&] { return EditorInputSurface(header).renderWindow(); };
    QTRY_COMPARE(renderWindow(), detached);
    QVERIFY(QTest::qWaitForWindowExposed(detached));
    detached->requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), renderWindow());
    verifySelection(0, "ClipEditor");
    if (QTest::currentTestFailed())
        return;

    const auto tabCenter = [&](int index) {
        return renderWindow()->mapFromGlobal(header->mapToGlobal(tabs->tabRect(index).center()))
            .toPoint();
    };
    QTest::mouseClick(renderWindow(), Qt::LeftButton, {}, tabCenter(1));
    QTRY_COMPARE(panel->currentPageId(), QStringLiteral("MixConsole"));
    QQuickItem *mixTab = nullptr;
    QVERIFY(QMetaObject::invokeMethod(strip, "tabAt", qReturnArg(mixTab), 1));
    QVERIFY(mixTab);
    mixTab->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(mixTab->hasActiveFocus());
    QTest::keyClick(renderWindow(), Qt::Key_Left);
    QTRY_COMPARE(panel->currentPageId(), QStringLiteral("ClipEditor"));
    // Qt filters moves that repeat the last global position, including the earlier click.
    QTest::mouseMove(renderWindow(), tabCenter(0));
    QTest::mouseMove(renderWindow(), tabCenter(1));
    QTRY_COMPARE(tabFill(1), themeFill(QStringLiteral("control.fill.hover")));

    QVERIFY(theme->applyTheme(ThemeIds::lightThemeId()));
    QTRY_COMPARE(tabFill(0), themeFill(QStringLiteral("selection.fill")));
    QTRY_COMPARE(tabFill(1), themeFill(QStringLiteral("control.fill.hover")));
    detached->close();
    QTRY_COMPARE(renderWindow(), &window);
    const QPoint center(window.width() / 2, window.height() / 2);
    QTest::mouseMove(&window, center);
    verifySelection(0, "ClipEditor");
}

void ApplicationGuiTests::clipDoubleClickRestoresAndActivatesTheDetachedEditor() {
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *bottom = window.findChild<BottomPanelView *>();
    auto *tracks = window.findChild<TrackCanvasItem *>();
    QVERIFY(bottom && tracks);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QTRY_VERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QVERIFY(window.setTrackPanelScale(1.5, 1.0));
    QVERIFY(window.centerTrackPanelAt(1920, 0));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QCoreApplication::processEvents();

    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    auto *trackItem = tracks;
    auto *trackInput = tracks->window();
    QVERIFY(trackInput && trackItem);
    const auto clipItem = trackItem->clipPresentation(singingClip->id());
    QVERIFY(clipItem);
    const auto visible = clipItem->viewportRect.intersected(trackItem->boundingRect());
    QVERIFY(!visible.isEmpty());
    const auto point = trackItem->mapToScene(visible.center()).toPoint();

    // A minimized editor window must come back and take focus from the
    // arrangement that received the double click.
    detached->showMinimized();
    QTRY_VERIFY(detached->windowStates().testFlag(Qt::WindowMinimized));
    window.raise();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QTest::mouseDClick(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_VERIFY(!detached->windowStates().testFlag(Qt::WindowMinimized));
    QTRY_VERIFY(detached->isVisible());
    QTRY_COMPARE(QGuiApplication::focusWindow(), detached);

    // A visible editor window behind the arrangement must be activated too.
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    QTest::mouseDClick(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseRelease(trackInput, Qt::LeftButton, Qt::NoModifier, point);
    QTRY_COMPARE(QGuiApplication::focusWindow(), detached);
}

void ApplicationGuiTests::projectDropCanCancelThenOpenTheDocument() {
    using AppOptionsGlobal::ProjectWindowMode;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("拖入工程.dspx"));
    createDroppedProject(path);
    if (QTest::currentTestFailed())
        return;
    const auto additional = directory.filePath(QStringLiteral("additional.dspx"));
    QVERIFY(QFile::copy(path, additional));
    const QScopedValueRollback preference(appOptions->general()->projectWindowMode);
    DocumentWindowManager windows(*context);
    auto &host = windows.createDocument();
    auto &other = windows.createDocument();
    const auto otherPath = directory.filePath(QStringLiteral("other.dspx"));
    auto &otherRuntime = *other.context->m_coreRuntime;
    {
        const SingletonRegistry::Scope scope(other.context->services());
        QVERIFY(otherRuntime.documents().saveDocument({.expected = otherRuntime.documentVersion()},
                                                     otherPath));
    }
    const auto otherVersion = otherRuntime.documentVersion();
    QVERIFY(QMetaObject::invokeMethod(host.window.get(), "detachBottomPanel"));
    auto *detached = host.window->detachedPanelWindow();
    QVERIFY(detached);
    QVERIFY(host.window->setEditorPanelVisibility(true, true));
    auto &runtime = *context->m_coreRuntime;
    Automation::TrackDraftDto unsaved;
    unsaved.name = QStringLiteral("Unsaved track");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, unsaved));
    QVERIFY(!historyManager->isOnSavePoint());
    const auto before = runtime.documentVersion();
    const auto *undo = historyManager->nextUndoEntry();
    for (bool discard : {false, true}) {
        QWindow *receiver = detached;
        QPoint dropPosition(20, 20);
        if (discard) {
            auto *tracks = host.window->findChild<TrackCanvasItem *>();
            QVERIFY(tracks);
            auto *item = tracks;
            receiver = tracks->window();
            QVERIFY(receiver && item && item->isVisible());
            dropPosition = TestSupport::quickCenter(item);
        }
        const auto mode = discard ? ProjectWindowMode::NewWindow : ProjectWindowMode::Ask;
        appOptions->general()->projectWindowMode = mode;
        bool answered = false;
        QTimer answer;
        answer.setInterval(10);
        connect(&answer, &QTimer::timeout, host.window.get(), [&] {
            QPointer<QDialog> dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            answer.stop();
            const auto closeOnFailure = qScopeGuard([&] {
                if (dialog && !answered)
                    dialog->reject();
            });
            QVERIFY(!qobject_cast<MessageDialog *>(dialog.data()));
            QVERIFY(dialog->windowHandle());
            QCOMPARE(dialog->windowHandle()->transientParent(), receiver);
            const auto text = discard ? MainWindow::tr("Don't save") : MainWindow::tr("Cancel");
            Button *choice = nullptr;
            for (auto *button : dialog->findChildren<Button *>()) {
                if (button->text() == text)
                    choice = button;
            }
            QVERIFY(choice);
            QTest::mouseClick(choice, Qt::LeftButton);
            answered = true;
        });
        answer.start();
        QList<QUrl> urls{QUrl::fromLocalFile(path)};
        if (discard) {
            urls.prepend(QUrl::fromLocalFile(otherPath));
            urls.append(QUrl::fromLocalFile(additional));
            urls.append(QUrl::fromLocalFile(path));
        }
        dropFiles(*receiver, urls, dropPosition);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(answered && !documentWorkflowController->busy());
        answer.stop();
        QCOMPARE(otherRuntime.documentVersion(), otherVersion);
        QCOMPARE(appOptions->general()->projectWindowMode, mode);
        if (!discard) {
            QCOMPARE(windows.documents().size(), 2U);
            QCOMPARE(runtime.documentVersion(), before);
            QCOMPARE(historyManager->nextUndoEntry(), undo);
            QCOMPARE(context->m_appModel->tracks().first()->name(), unsaved.name);
            continue;
        }
        QVERIFY(runtime.documentVersion().documentId != before.documentId);
        QCOMPARE(QFileInfo(documentWorkflowController->projectPath()).canonicalFilePath(),
                 QFileInfo(path).canonicalFilePath());
        const auto *extra = windows.findPath(additional);
        QVERIFY(extra);
        QTRY_COMPARE(extra->context->m_coreRuntime->documentPath(), additional);
        QCOMPARE(windows.documents().size(), 3U);
        QCOMPARE(context->m_appModel->tracks().size(), 1);
        QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Dropped track"));
        auto *list = host.window->findChild<TrackListView *>();
        QVERIFY(list);
        QTRY_COMPARE(list->trackCount(), 1);
        auto *control = list->trackAt(0);
        QVERIFY(control);
        QCOMPARE(control->name(), QStringLiteral("Dropped track"));
        QTRY_VERIFY(host.window->title().contains(QFileInfo(path).completeBaseName()));
        QVERIFY(historyManager->isOnSavePoint());
        QVERIFY(!historyManager->canUndo());
    }
}

void ApplicationGuiTests::mixedFileDropRejectsAtomicallyAndAllowsTheNextImport() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto projectPath = directory.filePath(QStringLiteral("project.dspx"));
    const auto audioPath = directory.filePath(QStringLiteral("导入.wav"));
    createDroppedProject(projectPath);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(TestSupport::writeWave(audioPath, QVector<float>(4800, 0.2f)));
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.playback().setPosition(commandContext(), 7200));
    const auto releaseAudio = qScopeGuard([&] {
        const auto reset = runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        QVERIFY(reset);
        QTRY_VERIFY(taskManager->tasks().isEmpty());
    });
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto tracksBefore = context->m_appModel->tracks();
    QMimeData unsupported;
    unsupported.setUrls({QUrl(QStringLiteral("https://example.invalid/project.dspx")),
                         QUrl::fromLocalFile(directory.filePath(QStringLiteral("notes.txt")))});
    QDragEnterEvent rejected(QPoint(20, 20), Qt::CopyAction, &unsupported, Qt::LeftButton,
                             Qt::NoModifier);
    QApplication::sendEvent(host.window.get(), &rejected);
    QVERIFY(!rejected.isAccepted());

    bool errorShown = false;
    QTimer acknowledge;
    acknowledge.setInterval(10);
    connect(&acknowledge, &QTimer::timeout, host.window.get(), [&] {
        QPointer<QDialog> dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        acknowledge.stop();
        const auto closeOnFailure = qScopeGuard([&] {
            if (dialog && !errorShown)
                dialog->reject();
        });
        QCOMPARE(dialog->windowTitle(), DocumentImportController::tr("Import"));
        Button *close = nullptr;
        for (auto *button : dialog->findChildren<Button *>()) {
            if (button->text() == DocumentImportController::tr("Close"))
                close = button;
        }
        QVERIFY(close);
        QTest::mouseClick(close, Qt::LeftButton);
        errorShown = true;
    });
    acknowledge.start();
    dropFiles(*host.window, {QUrl::fromLocalFile(projectPath), QUrl::fromLocalFile(audioPath)});
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(errorShown);
    acknowledge.stop();
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(context->m_appModel->tracks(), tracksBefore);
    QVERIFY(!historyManager->canUndo());

    dropFiles(*host.window, {QUrl::fromLocalFile(audioPath)});
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(context->m_appModel->tracks().size(), tracksBefore.size() + 1);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    const auto *importedTrack = context->m_appModel->tracks().last();
    QCOMPARE(importedTrack->clips().count(), 1);
    const auto *audio = dynamic_cast<const AudioClip *>(*importedTrack->clips().begin());
    QVERIFY(audio);
    QCOMPARE(QFileInfo(audio->path()).canonicalFilePath(),
             QFileInfo(audioPath).canonicalFilePath());
    QCOMPARE(audio->start() + audio->clipStart(), 7200);
    QCOMPARE(audio->audioInfo().frames, 4800);
    QCOMPARE(audio->playLengthMs(), 100.0);
    auto *list = host.window->findChild<TrackListView *>();
    QVERIFY(list);
    QTRY_COMPARE(list->trackCount(), tracksBefore.size() + 1);
    auto *control = list->trackAt(list->trackCount() - 1);
    QVERIFY(control);
    QCOMPARE(control->name(), QFileInfo(audioPath).baseName());
    QVERIFY(runtime.documentVersion().revision > before.revision);
    historyManager->undo();
    QCOMPARE(context->m_appModel->tracks(), tracksBefore);
    QTRY_COMPARE(list->trackCount(), tracksBefore.size());
    QVERIFY(!historyManager->canUndo());

    auto *canvas = host.window->findChild<TrackCanvasItem *>();
    QVERIFY(canvas);
    auto *item = canvas;
    auto *input = canvas->window();
    QVERIFY(item && input && item->isVisible());
    constexpr auto targetTick = 1920;
    QVERIFY(host.window->centerTrackPanelAt(targetTick, 0));
    const auto x = TestSupport::trackSceneX(canvas, targetTick) - item->scrollOffset().x();
    const QPointF target(x, 18);
    QVERIFY(item->boundingRect().contains(target));
    QVERIFY(!tracksBefore.isEmpty());
    auto *targetTrack = tracksBefore.first();
    const auto clipsOnTarget = [targetTrack] {
        const auto clips = targetTrack->clips();
        return QList<Clip *>(clips.cbegin(), clips.cend());
    };
    const auto beforeDropClips = clipsOnTarget();
    dropFiles(*input, {QUrl::fromLocalFile(audioPath)}, item->mapToScene(target).toPoint());
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(targetTrack->clips().count(), beforeDropClips.size() + 1);
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    QCOMPARE(context->m_appModel->tracks(), tracksBefore);
    const auto afterDropClips = clipsOnTarget();
    const auto newlyDropped = std::find_if(afterDropClips.cbegin(), afterDropClips.cend(),
                                         [&beforeDropClips](Clip *clip) {
                                             return !beforeDropClips.contains(clip);
                                         });
    QVERIFY(newlyDropped != afterDropClips.cend());
    const auto *dropped = dynamic_cast<const AudioClip *>(*newlyDropped);
    QVERIFY(dropped);
    QCOMPARE(dropped->start() + dropped->clipStart(), targetTick);
    historyManager->undo();
    QCOMPARE(clipsOnTarget(), beforeDropClips);
    QCOMPARE(context->m_appModel->tracks(), tracksBefore);
}

void ApplicationGuiTests::detachedBottomPanelReattachesWithItsEditingContext_data() {
    QTest::addColumn<bool>("useNativeFrame");
    QTest::newRow("native-frame") << true;
    QTest::newRow("frameless") << false;
}

void ApplicationGuiTests::detachedBottomPanelReattachesWithItsEditingContext() {
    QFETCH(bool, useNativeFrame);
    MainWindowFixture host(MainWindowFixture::MenuPlacement::InWindow, useNativeFrame);
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    window.requestActivate();
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    auto *workspace = &window;
    QVERIFY(workspace);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QVERIFY(window.setPianoRollEditMode(EditorViewGlobal::DrawPitch));
    QTRY_VERIFY(window.isActive());
    QCoreApplication::processEvents();
    const auto before = context->m_coreRuntime->documentVersion();
    const auto sizes = workspace->panelSizes();
    auto *pianoEditor = bottom->findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoEditor);
    QPointer<PianoRollCanvasItem> canvas = pianoEditor;
    QVERIFY(canvas && canvas->isVisible());
    QCOMPARE(canvas->window(), workspace);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isTopLevel() && detached->isVisible());
    QCOMPARE(detached->editor(), bottom);
    auto *floatingWorkspace = detached;
    QVERIFY(floatingWorkspace);
    QCOMPARE(canvas->window(), floatingWorkspace);
    QVERIFY(floatingWorkspace->editorPane()->isAncestorOf(canvas));
    QVERIFY(!workspace->editor());
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QCOMPARE(bottom->clipEditorView()->viewState().editMode, EditorViewGlobal::DrawPitch);
    auto *mix = bottom->findChild<MixConsoleView *>();
    QVERIFY(mix);
    QPointer<QQuickItem> mixer = mix->quickContent();
    QVERIFY(mixer && !mixer->isVisible());
    clickPanelTab(*bottom, mix->tabName());
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(bottom->currentPageId(), QStringLiteral("MixConsole"));
    QVERIFY(mixer && mixer->isVisible());
    QCOMPARE(mixer->window(), floatingWorkspace);
    QVERIFY(!canvas->isVisible());
    QCloseEvent close;
    QApplication::sendEvent(detached, &close);
    QVERIFY(!close.isAccepted());
    QVERIFY(!detached->isVisible());
    QVERIFY(bottom->quickContent()->isVisible());
    QCOMPARE(detached->editor(), nullptr);
    QCOMPARE(bottom->quickContent()->window(), &window);
    QCOMPARE(workspace->editor(), bottom);
    QCOMPARE(canvas->window(), workspace);
    QVERIFY(mixer && mixer->isVisible());
    QCOMPARE(mixer->window(), workspace);
    QVERIFY(workspace->editorPane()->isAncestorOf(canvas));
    QTRY_COMPARE(workspace->panelSizes(), sizes);
    QCOMPARE(bottom->currentPageId(), QStringLiteral("MixConsole"));
    clickPanelTab(*bottom, bottom->clipEditorView()->tabName());
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(bottom->currentPageId(), QStringLiteral("ClipEditor"));
    QVERIFY(canvas->isVisible() && !mixer->isVisible());
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QCOMPARE(appStatus->activeClipId.get(), singingClip->id());
    QCOMPARE(bottom->clipEditorView()->viewState().editMode, EditorViewGlobal::DrawPitch);

    // Reopening the same detached window must retain the editing state. A
    // native close request (including the macOS red button) must dock it back.
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(window.detachedPanelWindow(), detached);
    QVERIFY(detached->isVisible());
    QVERIFY(QTest::qWaitForWindowExposed(detached));
    detached->requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), detached);
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QTRY_COMPARE(floatingWorkspace->activeFocusItem(), canvas.data());
    QSignalSpy reattach(detached, &DetachedPanelWindow::reattachRequested);
    detached->close();
    QCOMPARE(reattach.count(), 1);
    QVERIFY(!detached->isVisible());
    window.requestActivate();
    QTRY_COMPARE(workspace->activeFocusItem(), canvas.data());
    QCOMPARE(detached->editor(), nullptr);
    QCOMPARE(bottom->quickContent()->window(), &window);
    QTRY_COMPARE(workspace->panelSizes(), sizes);
    QVERIFY(bottom->clipEditorView()->hasActiveSingingClip());
    QCOMPARE(appStatus->activeClipId.get(), singingClip->id());
    QCOMPARE(bottom->clipEditorView()->viewState().editMode, EditorViewGlobal::DrawPitch);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::detachedPanelUsesReducedMainTitleBar_data() {
    QTest::addColumn<bool>("useNativeFrame");
    QTest::newRow("native-frame") << true;
    QTest::newRow("frameless") << false;
}

void ApplicationGuiTests::detachedPanelUsesReducedMainTitleBar() {
    QFETCH(bool, useNativeFrame);
    const auto mainPlan = TitleBarSections::forMainWindow(false, ChromePlatform::Windows);
    const auto detachedPlan = TitleBarSections::forDetachedPanel(false, ChromePlatform::Windows);
    QVERIFY(mainPlan.appIconInset && mainPlan.systemButtons);
    QVERIFY(mainPlan.mainMenu && mainPlan.projectSelector && mainPlan.documentActions &&
            mainPlan.playback);
    QVERIFY(detachedPlan.appIconInset && detachedPlan.systemButtons);
    QVERIFY(detachedPlan.mainMenu && detachedPlan.playback);
    QVERIFY(!detachedPlan.projectSelector && !detachedPlan.documentActions);
    QCOMPARE(detachedPlan.leftMargin, mainPlan.leftMargin);

    TestSupport::MainWindowFixture host(MainWindowFixture::MenuPlacement::PlatformDefault,
                                       useNativeFrame);
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    auto *mainChrome = window.titleBar();
    QVERIFY(mainChrome);
    QVERIFY(mainChrome->menuView() && mainChrome->playbackView());
    QVERIFY(mainChrome->titleComboBox() && mainChrome->actionButtonsView());

    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    QCOMPARE(detached->editor(), bottom);
    auto *chrome = detached->titleBar();
    QVERIFY(chrome);
    QVERIFY(chrome->menuView() && chrome->playbackView());
    QVERIFY(!chrome->titleComboBox());
    QVERIFY(!chrome->actionButtonsView());
    window.setTitle(QStringLiteral("Glass Piano"));
    auto *bar = chrome->quickTitleBarItem();
    auto *captionSlot = bar->property("captionSlot").value<QQuickItem *>();
    QVERIFY(captionSlot);
    auto *captionItem = captionSlot->property("control").value<QQuickItem *>();
    QCOMPARE(captionItem && captionItem->isVisible(), !useNativeFrame);
    if (!useNativeFrame) {
        QCOMPARE(captionItem->property("title").toString(), detached->title());
        QCOMPARE(captionItem->window(), detached);
        QVERIFY(captionItem->width() >= chrome->fontMetrics().horizontalAdvance(window.title()));
        QCOMPARE(captionItem->property("elide").toInt(), int(Qt::ElideRight));
        const auto *accessible = QAccessible::queryAccessibleInterface(captionItem);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::StaticText);
        QCOMPARE(accessible->text(QAccessible::Name), detached->title());

        const QRectF leftEdge(captionItem->mapToScene(QPointF()),
                              QSizeF(captionItem->width() / 3, captionItem->height()));
        detached->setTitle(QStringLiteral("I"));
        const auto firstTitle = TestSupport::grabQuickRect(*detached, leftEdge);
        QVERIFY(!firstTitle.isNull());
        detached->setTitle(QStringLiteral("W"));
        QVERIFY2(TestSupport::grabQuickRect(*detached, leftEdge) != firstTitle,
                 "Short window titles must be painted at the left edge of the caption");
        const auto captionWidth = captionItem->width();
        const auto minimumWidth = chrome->minimumSizeHint().width();
        const QString longTitle(512, u'W');
        detached->setTitle(longTitle);
        QTRY_COMPARE(accessible->text(QAccessible::Name), longTitle);
        QCOMPARE(captionItem->width(), captionWidth);
        QCOMPARE(chrome->minimumSizeHint().width(), minimumWidth);

        {
            const auto originalFont = QApplication::font();
            const auto restoreFont = qScopeGuard([&] { QApplication::setFont(originalFont); });
            auto *transportPopup = chrome->playbackView()->findChild<TransportPopupWindow *>();
            QVERIFY(transportPopup);
            const QSignalSpy transportFontChanged(transportPopup,
                                                  &TransportPopupWindow::appearanceChanged);
            auto changedFont = originalFont;
            changedFont.setItalic(!changedFont.italic());
            QApplication::setFont(changedFont);
            QTRY_COMPARE(captionItem->property("titleFont").value<QFont>(), changedFont);
            QCOMPARE(chrome->menuView()->font(), changedFont);
            QCOMPARE(mainChrome->titleComboBox()->popupWindow()->property("controlFont")
                         .value<QFont>(),
                     changedFont);
            QTRY_VERIFY(!transportFontChanged.isEmpty());
            QCOMPARE(transportPopup->controlFont(), changedFont);
        }

        auto *theme = ThemeManager::instance();
        const auto previousTheme = theme->currentThemeId();
        const auto restoreTheme = qScopeGuard([&] { theme->applyTheme(previousTheme); });
        for (const auto &id : {ThemeIds::lightThemeId(), ThemeIds::defaultThemeId()}) {
            QVERIFY(theme->applyTheme(id));
            const QColor systemInk(id == ThemeIds::lightThemeId() ? Qt::red : Qt::blue);
            QVERIFY(QQmlProperty::write(bar, "palette.windowText", systemInk));
            QVERIFY(QQmlProperty::write(bar, "palette.mid", systemInk));
            QVERIFY(QQmlProperty::write(bar, "palette.buttonText", systemInk));
            QTRY_COMPARE(captionItem->property("ink").value<QColor>(),
                         theme->semanticColor(QStringLiteral("text.primary")));
            QCOMPARE(bar->property("dividerColor").value<QColor>(),
                     theme->semanticColor(QStringLiteral("border.subtle")));
            if (auto *button = chrome->quickSystemButton(WindowControl::Close))
                QCOMPARE(button->property("ink").value<QColor>(),
                         theme->semanticColor(QStringLiteral("control.foreground.default")));
        }
        UiLanguageManager language;
        QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
        language.setPreference(UiLanguageManager::SimplifiedChinese);
        QTRY_VERIFY(detached->title().endsWith(QStringLiteral("编辑")));
        QTRY_COMPARE(accessible->text(QAccessible::Name), detached->title());
        language.setPreference(UiLanguageManager::English);
        QTRY_VERIFY(detached->title().endsWith(QStringLiteral("Edit")));
        QTRY_COMPARE(accessible->text(QAccessible::Name), detached->title());
    }
    const auto expected = TitleBarSections::forDetachedPanel(useNativeFrame);
    QCOMPARE(chrome->quickTrafficLightArea() != nullptr, expected.trafficLightArea);
    for (auto role : {WindowControl::Minimize, WindowControl::Maximize, WindowControl::Close})
        QCOMPARE(chrome->quickSystemButton(role) != nullptr, expected.systemButtons);
    if (!expected.systemButtons) {
        // Removing the custom buttons leaves the existing stretch to align
        // transport controls at the right edge, with the usual six-pixel gap.
        auto *bar = chrome->quickTitleBarItem();
        auto *transport = chrome->playbackView()->quickTransportItem();
        QVERIFY(bar && transport && transport->window() == detached);
        QTRY_COMPARE(transport->mapRectToItem(bar, transport->boundingRect()).right(),
                     bar->width() - 6);
    }
#ifdef Q_OS_MAC
    QCOMPARE(detached->flags().testFlag(Qt::ExpandedClientAreaHint), !useNativeFrame);
    QCOMPARE(detached->flags().testFlag(Qt::NoTitleBarBackgroundHint), !useNativeFrame);
    if (!useNativeFrame) {
        QTRY_COMPARE(detached->titlePane()->y(), 0);
        QTRY_COMPARE(chrome->quickTitleBarItem()->mapToScene(QPointF()).y(), 0);
        QVERIFY(detached);
        QTRY_COMPARE(detached->frameMargins().top(), 0);
        QCOMPARE(chrome->quickTrafficLightArea()->size(), QSizeF(74, 40));
    }
#endif

    // Window management lives in the chrome now; the panel toolbar has no
    // system buttons of its own.
    auto *panelTitle = bottom->titleBar()->quickContent();
    QVERIFY(panelTitle && panelTitle->window() == detached);
    QVERIFY(!panelTitle->findChild<QQuickItem *>("MinimizeButton"));
    QVERIFY(!panelTitle->findChild<QQuickItem *>("MaximizeButton"));
    QVERIFY(!panelTitle->findChild<QQuickItem *>("CloseButton"));

    // The panel card is inset from the window edges like the main window content.
    auto *contentHost = detached;
    auto *panel = bottom->quickContent();
    QVERIFY(contentHost && contentHost->editorPane()->isAncestorOf(panel));
    auto *title = chrome->quickTitleBarItem();
    QVERIFY(title && title->window() == panel->window());
    QTRY_COMPARE(panel->mapRectToScene(panel->boundingRect()).toRect(),
                 QRect(QPoint(), contentHost->size()).adjusted(6, qRound(title->height()), -6, -6));
}

void ApplicationGuiTests::detachedPanelIsAnIndependentTopLevelWindow() {
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    // A parented top-level window is still a secondary window: Qt gives it to
    // the platform as an owned window, which loses the taskbar entry and the
    // normal z-order. These invariants are what keep that regression out.
    QCOMPARE(detached->parent(), nullptr);
    QVERIFY(detached->isTopLevel());
    QVERIFY(!window.findChild<DetachedPanelWindow *>());
    QVERIFY(QGuiApplication::topLevelWindows().contains(detached));
    QVERIFY(detached);
    QCOMPARE(detached->transientParent(), nullptr);
    QVERIFY(!detached->flags().testFlag(Qt::WindowStaysOnTopHint));

    const auto expectedTitle = [&] {
#ifdef Q_OS_WIN
        return QStringLiteral("%1 - %2").arg(window.title(), bottom->currentPageName());
#else
        return QStringLiteral("%1 — %2").arg(window.title(), bottom->currentPageName());
#endif
    };
    QCOMPARE(detached->title(), expectedTitle());
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    QCOMPARE(bottom->currentPageId(), QStringLiteral("MixConsole"));
    QCOMPARE(detached->title(), expectedTitle());
}

void ApplicationGuiTests::documentWindowsPresentTheirControlsWithoutWidgets() {
    class WidgetObserver final : public QObject {
    public:
        QStringList created;
        bool eventFilter(QObject *object, QEvent *event) override {
            if (event->type() == QEvent::Create && object->isWidgetType())
                created.append(QString::fromLatin1(object->metaObject()->className()));
            return false;
        }
    } observer;
    const auto widgets = QApplication::allWidgets();
    qApp->installEventFilter(&observer);
    const auto checkWidgets = [&] {
        auto unexpected = observer.created;
        for (auto *widget : QApplication::allWidgets()) {
            if (!widgets.contains(widget))
                unexpected.append(QStringLiteral("%1(%2)").arg(widget->metaObject()->className(),
                                                                widget->objectName()));
        }
        QVERIFY2(unexpected.isEmpty(), qPrintable(unexpected.join(QStringLiteral(", "))));
    };
    MainWindowFixture fixture(MainWindowFixture::MenuPlacement::InWindow, false);
    fixture.show();
    auto &window = *fixture.window;
    auto *panel = window.editor();
    QVERIFY(panel && panel->panelVisible());
    auto *content = panel->quickContent();
    QCOMPARE(content->window(), &window);
    auto *menu = window.menuView();
    QVERIFY(menu && !menu->topLevelMenuActions().isEmpty());
    auto *first = menu->topLevelMenuActions().first();
    auto *file = QuickMenu::fromAction(first);
    QVERIFY(file && menu->quickStrip());
    QTest::mouseClick(&window, Qt::LeftButton, {},
                      menu->quickStrip()->mapToScene(menu->actionGeometry(first).center()).toPoint());
    QTRY_VERIFY(menu->menuSurface(file));
    QTest::keyClick(menu->menuSurface(file)->window(), Qt::Key_Escape);
    QTRY_VERIFY(!menu->menuSurface(file));
    checkWidgets();
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    QVERIFY(QMetaObject::invokeMethod(&window, "detachBottomPanel"));
    auto *floating = window.detachedPanelWindow();
    QVERIFY(floating && QTest::qWaitForWindowExposed(floating));
    QCOMPARE(content->window(), floating);
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    checkWidgets();
    window.dockPanel();
    QCOMPARE(content->window(), &window);
    checkWidgets();
}

void ApplicationGuiTests::detachedPanelRestoresSavedGeometry() {
    const auto previousGeometry = appOptions->window()->detachedPanelGeometry();
    const auto restoreGeometry = qScopeGuard([&] {
        appOptions->window()->setDetachedPanelGeometry(previousGeometry);
        appOptions->saveAndNotify(AppOptionsGlobal::Window);
    });

    QSize expectedSize;
    {
        MainWindowFixture first;
        first.show();
        if (QTest::currentTestFailed())
            return;
        auto *bottom = first.window->findChild<BottomPanelView *>();
        QVERIFY(bottom);
        clickPanelButton(*bottom, "btnPanelDetach");
        if (QTest::currentTestFailed())
            return;
        auto *detached = first.window->detachedPanelWindow();
        QVERIFY(detached && detached->isVisible());
        detached->setGeometry(QRect(QPoint(80, 80), QSize(1000, 480)));
        QCoreApplication::processEvents();
        expectedSize = detached->size();
        QVERIFY(expectedSize.isValid());
        detached->close();
        QTRY_VERIFY(!detached->isVisible());
        QCOMPARE(appOptions->window()->detachedPanelGeometry(), previousGeometry);
        const auto remembered = first.window->detachedGeometry();
        QVERIFY(!remembered.isEmpty());
        appOptions->window()->setDetachedPanelGeometry(remembered);
    }
    if (QTest::currentTestFailed())
        return;

    {
        MainWindowFixture second;
        second.show();
        if (QTest::currentTestFailed())
            return;
        auto *bottom = second.window->findChild<BottomPanelView *>();
        QVERIFY(bottom);
        clickPanelButton(*bottom, "btnPanelDetach");
        if (QTest::currentTestFailed())
            return;
        auto *detached = second.window->detachedPanelWindow();
        QVERIFY(detached && detached->isVisible());
        QTRY_COMPARE(detached->size(), expectedSize);
    }

    QWidget legacy;
    const auto available = QGuiApplication::primaryScreen()->availableGeometry();
    const auto legacySize = QSize(1100, 400).boundedTo(available.size() - QSize(64, 64));
    QRect legacyRect(QPoint(), legacySize);
    legacyRect.moveCenter(available.center());
    legacy.setGeometry(legacyRect);
    legacy.show();
    QVERIFY(QTest::qWaitForWindowExposed(&legacy));
    const auto normal = legacy.saveGeometry();
    legacy.showMaximized();
    QTRY_VERIFY(legacy.isMaximized());
    const auto maximized = legacy.saveGeometry();
    legacy.close();

#ifdef Q_OS_WIN
    const bool frameStyles[] = {true, false};
#else
    const bool frameStyles[] = {true};
#endif
    for (const bool useNativeFrame : frameStyles) {
        for (const bool restoreMaximized : {false, true}) {
            appOptions->window()->setDetachedPanelGeometry(restoreMaximized ? maximized : normal);
            MainWindowFixture fixture(MainWindowFixture::MenuPlacement::InWindow, useNativeFrame);
            fixture.show();
            if (QTest::currentTestFailed())
                return;
            auto *bottom = fixture.window->findChild<BottomPanelView *>();
            QVERIFY(bottom);
            clickPanelButton(*bottom, "btnPanelDetach");
            if (QTest::currentTestFailed())
                return;
            auto *detached = fixture.window->detachedPanelWindow();
            QVERIFY(detached && detached->isVisible());
            QTRY_COMPARE(detached->windowState(),
                         restoreMaximized ? Qt::WindowMaximized : Qt::WindowNoState);
            if (restoreMaximized)
                detached->showNormal();
            QTRY_COMPARE(detached->size(), legacySize);
        }
    }
}

void ApplicationGuiTests::detachedPanelWindowIsRegisteredForFrameEffects() {
    // MainWindowFixture uses a native frame, which is the mode where the DWM
    // border is drawn by the system instead of by QWindowKit.
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());

    auto *theme = ThemeManager::instance();
    const auto previous = theme->currentThemeId();
    const auto restore = qScopeGuard([&] { theme->applyTheme(previous); });
    for (const auto &id : {ThemeIds::lightThemeId(), ThemeIds::defaultThemeId()}) {
        QVERIFY(theme->applyTheme(id));
        QTRY_COMPARE(detached->color(), theme->semanticColor(QStringLiteral("surface.window")));
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() == QStringLiteral("windows") &&
            QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11) {
            BOOL dark = FALSE;
            QVERIFY(SUCCEEDED(DwmGetWindowAttribute(reinterpret_cast<HWND>(detached->winId()),
                                                    DWMWA_USE_IMMERSIVE_DARK_MODE, &dark,
                                                    sizeof(dark))));
            QCOMPARE(bool(dark), id == ThemeIds::defaultThemeId());
        }
#endif
    }
}

void ApplicationGuiTests::detachButtonUsesRegularFluentIcon() {
    QVERIFY(QFile::exists(QStringLiteral(":svg/icons/panel_separate_window_20_regular.svg")));
    QVERIFY(!QFile::exists(QStringLiteral(":svg/icons/panel_separate_window_20_filled.svg")));

    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto *bottom = host.window->findChild<BottomPanelView *>();
    QVERIFY(bottom);
    auto *detach = TestSupport::panelButton(*bottom, "btnPanelDetach");
    QVERIFY(detach && detach->isVisible());
    QCOMPARE(detach->window(), host.window.get());
    const auto images = detach->findChildren<QQuickItem *>();
    QVERIFY(std::any_of(images.cbegin(), images.cend(), [](const QQuickItem *item) {
        return item->property("source").toUrl().path().contains("panel_separate_window_20_regular")
               && item->property("status").toInt() == 1;
    }));
}

void ApplicationGuiTests::detachedMenuSaveActionsReachDocumentWorkflow() {
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    // Only the primary menu exists before the panel is detached.
    auto *primaryMenu = window.menuView();
    QVERIFY(primaryMenu);
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    auto *secondaryMenu = detached->menuView();
    QVERIFY(secondaryMenu && secondaryMenu != primaryMenu);

    const auto nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled); });
    for (auto *menu : {primaryMenu, secondaryMenu}) {
        for (auto *action : {menu->actionSave(), menu->actionSaveAs()}) {
            QPointer<QWindow> origin;
            QTimer cancel;
            connect(&cancel, &QTimer::timeout, &window, [&] {
                if (auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                    origin = picker->windowHandle()->transientParent();
                    picker->reject();
                }
            });
            cancel.start(10);
            action->trigger();
            QTRY_COMPARE(origin.data(), menu == primaryMenu ? static_cast<QWindow *>(&window)
                                                            : static_cast<QWindow *>(detached));
            QTRY_VERIFY(!documentWorkflowController->busy());
        }
    }
}

void ApplicationGuiTests::detachedMenuGlobalDialogsBlockAllProjects_data() {
    QTest::addColumn<bool>("forceOverflow");
    QTest::newRow("platform-default") << false;
    QTest::newRow("overflowed") << true;
}

void ApplicationGuiTests::detachedMenuGlobalDialogsBlockAllProjects() {
    QFETCH(bool, forceOverflow);
    const QScopedValueRollback detachEnabled(appOptions->developer()->enablePanelDetach, true);
    DocumentWindowManager projects(*context);
    auto &other = *projects.createDocument().window;
    auto &document = projects.createDocument();
    const SingletonRegistry::Scope scope(document.context->services());
    auto &window = *document.window;
    window.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    QVERIFY(window.setEditorPanelVisibility(true, true));
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    clickPanelButton(*bottom, "btnPanelDetach");
    if (QTest::currentTestFailed())
        return;
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    auto *menu = detached->menuView();
    QVERIFY(menu);

    if (forceOverflow) {
        if (menu->isNativeMenuBar())
            QSKIP("Native menu bars do not use the window's overflow layout");
        TestSupport::resizeInlineMenu(*menu, 0);
        QTRY_COMPARE(menu->overflowedMenuActions().size(), menu->topLevelMenuActions().size());
    }

    const auto findCommand = [menu](const QString &label) -> QAction * {
        for (auto *entry : menu->topLevelMenuActions()) {
            auto *submenu = QuickMenu::fromAction(entry);
            if (!submenu)
                continue;
            for (auto *action : submenu->actions()) {
                auto text = action->text();
                text.remove(QLatin1Char('&'));
                if (text.startsWith(label))
                    return action;
            }
        }
        return nullptr;
    };
    for (const auto *label : {"General", "Manage packages", "About..."}) {
        auto *action = findCommand(QString::fromLatin1(label));
        QVERIFY2(action, label);
        action->trigger();
        QTRY_VERIFY(QApplication::activeModalWidget());
        QPointer<QWidget> modal = QApplication::activeModalWidget();
        QVERIFY(modal->windowHandle());
        QCOMPARE(modal->windowHandle()->transientParent(), detached);
        QCOMPARE(modal->windowModality(), Qt::ApplicationModal);
        QCOMPARE(WindowDialogs::blockingWindow(window), modal->windowHandle());
        QCOMPARE(WindowDialogs::blockingWindow(other), modal->windowHandle());
        modal->close();
        QTRY_VERIFY(modal.isNull());
        QVERIFY(!WindowDialogs::blockingWindow(other));
    }
}

void ApplicationGuiTests::standaloneOptionsDialogBlocksBackgroundInteraction() {
    auto &runtime = *context->m_coreRuntime;
    const auto options = runtime.settings().getSettings();
    QVERIFY(options);
    const auto restoreOptions =
        qScopeGuard([&] { runtime.settings().updateAppearance({}, options.get().appearance); });
    MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    const auto noteId = insertSelectedNote();
    QVERIFY(noteId >= 0);
    auto &window = *host.window;
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    auto *bottom = window.findChild<BottomPanelView *>();
    auto *workspace = &window;
    auto *piano = bottom ? bottom->findChild<PianoRollCanvasItem *>() : nullptr;
    QVERIFY(bottom && workspace && piano);
    bottom->clipEditorView()->onActiveClipChanged(singingClip->id());
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    auto *canvas = piano;
    QCOMPARE(canvas->window(), workspace);
    QTRY_COMPARE(QGuiApplication::focusWindow(), workspace);
    QTRY_VERIFY(canvas->hasActiveFocus());
    const auto *note = singingClip->findNoteById(noteId);
    QVERIFY(note);
    QVERIFY(window.centerPianoRollAt(
        singingClip->start() + note->localStart() + note->length() * 0.5, note->keyIndex()));
    auto *menu = window.menuView();
    QVERIFY(menu);
    QAction *undo = nullptr;
    for (auto *entry : menu->actions()) {
        if (auto *submenu = QuickMenu::fromAction(entry)) {
            for (auto *action : submenu->actions()) {
                if (action->shortcut() == QKeySequence("Ctrl+Z"))
                    undo = action;
            }
        }
    }
    QVERIFY(undo);
    QVERIFY(undo->isEnabled());
    QSignalSpy undoRequested(undo, &QAction::triggered);
    const auto before = runtime.documentVersion();
    const auto *historyEntry = historyManager->nextUndoEntry();
    QVERIFY(historyEntry);
    const auto exercisePanel = [&](AppOptionsDialog *panel, bool change) {
        QVERIFY(panel);
        auto *animation = TestSupport::settingsItem(panel->rootObject(),
                                                    QStringLiteral("appearanceAnimationEnabled"));
        QVERIFY(animation);
        QTRY_VERIFY(animation->isVisible());
        if (change)
            TestSupport::clickSetting(*panel, animation);
        QCOMPARE(animation->property("checked").toBool(),
                 !options.get().appearance.animationEnabled);
        QCOMPARE(appOptions->appearance()->animationEnabled,
                 animation->property("checked").toBool());
        QTest::keySequence(panel, undo->shortcut());
        QVERIFY(undoRequested.isEmpty());
        QVERIFY(singingClip->findNoteById(noteId));
        QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    };
    for (const bool change : {true, false}) {
        openAppearanceFromMenu(window);
        QTRY_VERIFY(qobject_cast<Dialog *>(QApplication::activeModalWidget()));
        QPointer<Dialog> observed = qobject_cast<Dialog *>(QApplication::activeModalWidget());
        auto *panel = observed->findChild<AppOptionsDialog *>();
        QVERIFY(panel);
        exercisePanel(panel, change);
        if (QTest::currentTestFailed())
            return;
        QTest::keyClick(panel, Qt::Key_Escape);
        QTRY_VERIFY(observed.isNull());
        // Offscreen has no window manager to reactivate the owner after a modal closes.
        if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
            window.requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), workspace);
        QTRY_VERIFY(canvas->hasActiveFocus());
    }
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(historyManager->nextUndoEntry(), historyEntry);
    // A shortcut first reveals a history target outside the viewport.
    const auto &focus = historyEntry->focusTransition();
    QVERIFY(focus);
    QTRY_COMPARE(window.focusVisibility(focus->after), HistoryFocusVisibility::Visible);
    QTest::keySequence(&window, undo->shortcut());
    QCOMPARE(undoRequested.count(), 1);
    QVERIFY(!singingClip->findNoteById(noteId));
}
