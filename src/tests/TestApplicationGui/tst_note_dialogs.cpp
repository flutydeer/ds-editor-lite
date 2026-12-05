#include "tst_application_gui.h"
#include "../TestSupport/WindowDialogs.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "../TestSupport/EditorContextMenus.h"
#include "../TestSupport/PointerInput.h"

#include "AppContext.h"
#include "Utils/LanguageDisplayUtils.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/TrackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "Modules/Inference/InferController.h"
#include "UI/Dialogs/Note/PhonemeEditorDialog.h"
#include "QuickParameterInputs.h"
#include "Utils/LanguageDisplayUtils.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Search/SearchDialog.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollCoord.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollView.h"
#include "UI/Views/ClipEditor/PianoRoll/PhonemeItem.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Window/MainWindow.h"

#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QImage>
#include <QMouseEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>
#include <QtTest/QTest>

#include <algorithm>

namespace {
    void enterPhoneText(QWidget &panel, QQuickItem *field, const QString &text) {
        QVERIFY(field);
        ParameterInputs::click(panel, *field);
        QTRY_VERIFY(field->hasActiveFocus());
        auto *window = panel.windowHandle();
        QTest::keySequence(window, QKeySequence::SelectAll);
        if (text.isEmpty()) {
            QTest::keyClick(window, Qt::Key_Backspace);
        } else {
            QApplication::clipboard()->setText(text);
            QTest::keySequence(window, QKeySequence::Paste);
        }
        QCOMPARE(field->property("text").toString(), text);
    }

    QPushButton *noteDialogButton(QWidget *parent, const QString &text) {
        for (auto *button : parent->findChildren<QPushButton *>()) {
            if (button->text() == text)
                return button;
        }
        return nullptr;
    }
}

void ApplicationGuiTests::noteLanguageMenuChangesOnlyTheSelectedWords_data() {
    QTest::addColumn<int>("choice");
    QTest::newRow("explicit-language") << 0;
    QTest::newRow("follow-singer") << 1;
}

void ApplicationGuiTests::noteLanguageMenuChangesOnlyTheSelectedWords() {
    QFETCH(int, choice);
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 3);
    const auto originalLanguage = notes.first()->language();
    QString selectedLanguage;
    if (choice == 0) {
        for (const auto &language : singingClip->singerInfo().languages()) {
            if (language.id() != originalLanguage) {
                selectedLanguage = language.id();
                break;
            }
        }
        if (selectedLanguage.isEmpty())
            QSKIP("The configured voicebank has no second language");
    }
    auto &runtime = *context->m_coreRuntime;
    const auto clipId = Automation::ClipId(singingClip->id());
    const auto manualPronunciation = notes.first()->pronunciation().result();
    QVERIFY(!manualPronunciation.isEmpty());
    QVERIFY(runtime.notes().setPronunciation(commandContext(), clipId,
                                             Automation::NoteId(notes.first()->id()), false,
                                             manualPronunciation));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    QCOMPARE(notes.first()->pronunciation().edited, manualPronunciation);
    const auto untouched = notes.last()->serialize();
    const auto firstLyric = notes.first()->lyric();
    const auto secondLyric = notes.at(1)->lyric();
    TestSupport::PianoRollWindow pianoWindow;
    auto &piano = pianoWindow.view();
    piano.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { piano.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(pianoWindow, {1000, 600});
    QVERIFY(piano.setViewScale(1.0, 1.0));
    QVERIFY(piano.centerAt(1920, 60));
    piano.onEditModeChanged(ClipEditorGlobal::Select);
    auto *canvas = piano.findChild<PianoRollCanvasItem *>();
    QVERIFY(canvas);
    QVERIFY(canvas->isVisible());
    const auto pointAt = [&](int tick) {
        return TestSupport::pianoPoint(*canvas, singingClip->start() + tick, 60);
    };
    TestSupport::pianoMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, pointAt(240));
    TestSupport::pianoMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, pointAt(720));
    QCOMPARE(appStatus->selectedNotes.get().size(), 2);
    QVERIFY(appStatus->selectedNotes.get().contains(notes.first()->id()));
    QVERIFY(appStatus->selectedNotes.get().contains(notes.at(1)->id()));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto point = pointAt(240);
    TestSupport::requestPianoMenu(*canvas, point);
    const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
    QQuickItem *menu = nullptr;
    QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
    auto *language = TestSupport::editorContextAction(
        *menu, PianoRollContextMenuController::tr("Language"));
    QVERIFY(language && language->isEnabled());
    auto *rootWindow = menu->window();
    QTest::mouseMove(rootWindow, TestSupport::quickCenter(language));
    QTest::keyClick(rootWindow, Qt::Key_Right);
    QQuickItem *languages = nullptr;
    QTRY_VERIFY((languages = TestSupport::editorContextMenu(rootWindow)));
    QString text = LanguageDisplayUtils::displayName(selectedLanguage);
    if (choice == 1)
        text = PianoRollContextMenuController::tr("Follow singer");
    else if (selectedLanguage == singingClip->singerInfo().defaultLanguage())
        text += PianoRollContextMenuController::tr(" (default)");
    auto *target = TestSupport::editorContextAction(*languages, text);
    QVERIFY(target && target->isEnabled());
    QVERIFY(!target->property("checked").toBool());
    TestSupport::clickEditorContextAction(target);
    QTRY_COMPARE(notes.first()->language(), selectedLanguage);
    QCOMPARE(notes.at(1)->language(), selectedLanguage);
    QCOMPARE(notes.first()->lyric(), firstLyric);
    QCOMPARE(notes.at(1)->lyric(), secondLyric);
    QVERIFY(notes.first()->pronunciation().edited.isEmpty());
    QCOMPARE(notes.last()->serialize(), untouched);
    // Language tasks also update derived pronunciations; the user edit has one undo entry.
    QVERIFY(runtime.documentVersion().revision > before.revision);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(notes.first()->language(), originalLanguage);
    QCOMPARE(notes.at(1)->language(), originalLanguage);
    QCOMPARE(notes.first()->pronunciation().edited, manualPronunciation);
    QCOMPARE(notes.last()->serialize(), untouched);
    QVERIFY(!historyManager->canUndo());
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
}

void ApplicationGuiTests::phonemeDurationResetConfirmsAdjacentChanges_data() {
    QTest::addColumn<bool>("accept");
    QTest::addColumn<bool>("selectBoth");
    QTest::newRow("cancel-adjacent-reset") << false << false;
    QTest::newRow("confirm-adjacent-reset") << true << false;
    QTest::newRow("selected-neighbours-need-no-prompt") << true << true;
}

void ApplicationGuiTests::phonemeDurationResetConfirmsAdjacentChanges() {
    QFETCH(bool, accept);
    QFETCH(bool, selectBoth);
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto clipId = Automation::ClipId(singingClip->id());
    Automation::NoteDraftDto first;
    first.localStart = 73;
    first.length = 407;
    first.keyIndex = 60;
    first.lyric = QStringLiteral("first");
    first.language = QStringLiteral("eng");
    auto second = first;
    second.localStart = 600;
    second.length = 360;
    second.keyIndex = 64;
    second.lyric = QStringLiteral("neighbour");
    QVERIFY(runtime.notes().insertNotes(commandContext(), clipId, {first, second}));
    QCOMPARE(singingClip->notes().count(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto notes = singingClip->notes().toList();
    PhonemeName onset;
    onset.language = QStringLiteral("eng");
    onset.name = QStringLiteral("l");
    onset.isOnset = true;
    PhonemeName vowel;
    vowel.language = QStringLiteral("eng");
    vowel.name = QStringLiteral("a");
    Phonemes firstPhones;
    firstPhones.nameSeq.original = {onset, vowel};
    firstPhones.nameSeq.edited = {onset, vowel};
    firstPhones.offsetSeq.original = {-40, 700};
    firstPhones.offsetSeq.edited = {-20, 350};
    auto secondPhones = firstPhones;
    secondPhones.offsetSeq.original = {0, 200};
    secondPhones.offsetSeq.edited = {-50, 200};
    QVERIFY(runtime.notes().setPhonemes(commandContext(), clipId,
                                        Automation::NoteId(notes.first()->id()), firstPhones));
    QVERIFY(runtime.notes().setPhonemes(commandContext(), clipId,
                                        Automation::NoteId(notes.last()->id()), secondPhones));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    TestSupport::PianoRollWindow pianoWindow;
    auto &piano = pianoWindow.view();
    piano.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { piano.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(pianoWindow, {1000, 600});
    QVERIFY(piano.setViewScale(1.0, 1.0));
    QVERIFY(piano.centerAt(1920, 62));
    piano.onEditModeChanged(ClipEditorGlobal::Select);
    auto *canvas = piano.findChild<PianoRollCanvasItem *>();
    QVERIFY(canvas);
    QVERIFY(canvas->isVisible());
    const auto pointAt = [&](int tick, int key) {
        return TestSupport::pianoPoint(*canvas, singingClip->start() + tick, key);
    };
    const auto position = pointAt(300, 60);
    TestSupport::pianoMouseClick(canvas, Qt::LeftButton, Qt::NoModifier, position);
    if (selectBoth)
        TestSupport::pianoMouseClick(canvas, Qt::LeftButton, Qt::ControlModifier,
                          pointAt(780, 64));
    QCOMPARE(appStatus->selectedNotes.get().size(), selectBoth ? 2 : 1);
    QVERIFY(appStatus->selectedNotes.get().contains(notes.first()->id()));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    bool promptSeen = false;
    QTimer answer;
    answer.setInterval(10);
    connect(&answer, &QTimer::timeout, &piano, [&] {
        auto *prompt = qobject_cast<MessageDialog *>(QApplication::activeModalWidget());
        if (!prompt)
            return;
        answer.stop();
        promptSeen = true;
        const auto close = qScopeGuard([&] {
            if (prompt->isVisible())
                prompt->reject();
        });
        QVERIFY(!selectBoth);
        QCOMPARE(prompt->windowTitle(), ClipController::tr("Reset phoneme durations"));
        QVERIFY(prompt->message().contains(QStringLiteral("neighbour")));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(notes.last()->phonemes().offsetSeq.edited, secondPhones.offsetSeq.edited);
        auto *button = noteDialogButton(prompt, accept ? ClipController::tr("Reset")
                                                       : ClipController::tr("Cancel"));
        QVERIFY(button);
        QTest::mouseClick(button, Qt::LeftButton);
    });
    TestSupport::requestPianoMenu(*canvas, position);
    const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
    QQuickItem *menu = nullptr;
    QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
    auto *action = TestSupport::editorContextAction(
        *menu, PianoRollContextMenuController::tr("Reset Phoneme Durations"));
    QVERIFY(action && action->isEnabled());
    auto *command = qvariant_cast<QAction *>(action->property("modelAction"));
    QVERIFY(command);
    QSignalSpy activated(command, &QAction::triggered);
    answer.start();
    TestSupport::clickEditorContextAction(action);
    QTRY_COMPARE(activated.size(), 1);
    answer.stop();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(promptSeen, !selectBoth);
    if (accept) {
        QVERIFY(notes.first()->phonemes().offsetSeq.edited.isEmpty());
        QVERIFY(notes.last()->phonemes().offsetSeq.edited.isEmpty());
        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        QVERIFY(runtime.history().undo(commandContext()));
    } else {
        QCOMPARE(runtime.documentVersion(), before);
    }
    QCOMPARE(notes.first()->phonemes().offsetSeq.edited, firstPhones.offsetSeq.edited);
    QCOMPARE(notes.last()->phonemes().offsetSeq.edited, secondPhones.offsetSeq.edited);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::phonemeDialogValidatesCommitsAndResetsThroughTheNoteMenu() {
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    Automation::NoteDraftDto draft;
    draft.localStart = 480;
    draft.length = 480;
    draft.keyIndex = 62;
    draft.lyric = QStringLiteral("la");
    draft.language = QStringLiteral("cmn");
    PhonemeName consonant;
    consonant.language = draft.language;
    consonant.name = QStringLiteral("l");
    PhonemeName vowel;
    vowel.language = draft.language;
    vowel.name = QStringLiteral("a");
    vowel.isOnset = true;
    draft.phonemes.nameSeq.original = {consonant, vowel};
    auto &runtime = *context->m_coreRuntime;
    const auto inserted = runtime.notes().insertNotes(
        commandContext(), Automation::ClipId(singingClip->id()), {draft});
    QVERIFY(inserted);
    QCOMPARE(singingClip->notes().count(), 1);
    auto *note = *singingClip->notes().begin();
    appStatus->selectedNotes = QList<int>{note->id()};
    TestSupport::PianoRollWindow pianoWindow;
    auto &pianoRoll = pianoWindow.view();
    pianoRoll.setDataContext(singingClip);
    const auto detachPianoRoll = qScopeGuard([&] { pianoRoll.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(pianoWindow, {900, 600});
    QVERIFY(pianoRoll.setViewScale(1.0, 1.0));
    QVERIFY(pianoRoll.centerAt(1920, 60));
    auto *canvas = pianoRoll.findChild<PianoRollCanvasItem *>();
    QVERIFY(canvas);
    QVERIFY(canvas->isVisible());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    QPointer<PhonemeEditorDialog> dialog;

    const auto openEditor = [&] {
        const auto point = TestSupport::pianoPoint(*canvas, singingClip->start() + 720, 62);
        TestSupport::requestPianoMenu(*canvas, point);
        const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        auto *edit = TestSupport::editorContextAction(
            *menu, PianoRollContextMenuController::tr("Edit Phonemes..."));
        TestSupport::clickEditorContextAction(edit);
        QTRY_VERIFY((dialog = qobject_cast<PhonemeEditorDialog *>(
                         QApplication::activeModalWidget())) &&
                    dialog->isVisible());
        dialog->activateWindow();
        QTRY_VERIFY(dialog->isActiveWindow());
    };

    openEditor();
    if (QTest::currentTestFailed())
        return;
    const auto rowItem = [&](int index) -> QQuickItem * {
        auto *list = ParameterInputs::find(*dialog, "phonemeRows");
        QQuickItem *row = nullptr;
        if (list) {
            QMetaObject::invokeMethod(list, "forceLayout");
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row),
                                      Q_ARG(int, index));
        }
        return row;
    };
    const auto field = [&](int index, const QString &name) {
        return ParameterInputs::find(rowItem(index), name);
    };
    const auto clickRowButton = [&](int index, const QString &name) {
        auto *item = field(index, name);
        QVERIFY(item);
        ParameterInputs::click(*dialog, *item);
    };
    const auto languageAt = [&](int index) {
        return dialog->phones()->data(dialog->phones()->index(index),
                                      PhonemeNameListModel::LanguageRole).toString();
    };

    QCOMPARE(dialog->phones()->rowCount({}), 2);
    auto *form = dialog->findChild<QQuickWidget *>(QStringLiteral("phonemeForm"));
    auto *list = ParameterInputs::find(*dialog, "phonemeRows");
    QVERIFY(form && list);
    const qreal bottom = list->property("contentHeight").toReal();
    QVERIFY(bottom > 0 && bottom < list->height());
    const auto backgroundPoint = list->mapToScene({list->width() / 2, (bottom + list->height()) / 2});
    const auto frame = form->grabFramebuffer();
    QVERIFY(!frame.isNull());
    const auto pixel = (backgroundPoint * frame.devicePixelRatio()).toPoint();
    QVERIFY(frame.rect().contains(pixel));
    QCOMPARE(frame.pixel(pixel), dialog->dialogColors().value("surface.window").value<QColor>().rgba());
    QSignalSpy finished(dialog.data(), &QDialog::finished);
    enterPhoneText(*dialog, field(0, "phoneName"), {});
    if (QTest::currentTestFailed())
        return;
    QTest::mouseClick(dialog->okButton(), Qt::LeftButton);
    QVERIFY(dialog->isVisible());
    QVERIFY(finished.isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(note->phonemeNameSeq().edited.isEmpty());

    enterPhoneText(*dialog, field(0, "phoneName"), QStringLiteral("m"));
    clickRowButton(0, "phoneOnset");
    clickRowButton(1, "phoneOnset");
    QCOMPARE(dialog->phonemeNames().size(), 2);
    QVERIFY(dialog->phonemeNames().at(0).isOnset);
    QVERIFY(!dialog->phonemeNames().at(1).isOnset);
    clickRowButton(1, "insertPhone");
    QCOMPARE(dialog->phones()->rowCount({}), 3);
    QCOMPARE(languageAt(1), draft.language);
    enterPhoneText(*dialog, field(1, "phoneName"), QStringLiteral("n"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(dialog->phonemeNames().at(1).name, QStringLiteral("n"));
    auto *language = field(1, "phoneLanguage");
    QVERIFY(language);
    ParameterInputs::choose(*dialog, *language, LanguageDisplayUtils::displayName("eng"),
                            ParameterInputs::ChoiceInput::Pointer);
    QCOMPARE(languageAt(1), QStringLiteral("eng"));
    QCOMPARE(dialog->phonemeNames().at(1).name, QStringLiteral("n"));

    const auto chooseRowAction = [&](int index, const QString &text, bool keyboard = false) {
        auto *row = rowItem(index);
        QVERIFY(row);
        auto *view = ParameterInputs::hostFor(*dialog, *row);
        QVERIFY(view);
        const auto position = row->mapToScene(QPointF(3, row->height() / 2)).toPoint();
        if (keyboard) {
            auto *button = field(index, "insertPhone");
            QVERIFY(button);
            dialog->activateWindow();
            QTRY_COMPARE(QGuiApplication::focusWindow(), dialog->windowHandle());
            view->setFocus(Qt::TabFocusReason);
            button->forceActiveFocus(Qt::TabFocusReason);
            QTRY_VERIFY(button->hasActiveFocus());
            QTest::keyClick(dialog->windowHandle(), Qt::Key_F10, Qt::ShiftModifier);
        } else {
            QTest::mouseClick(view, Qt::RightButton, Qt::NoModifier, position);
        }
        auto *menu = view->rootObject()->findChild<QObject *>("phoneRowMenu");
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("visible").toBool());
        const int count = menu->property("count").toInt();
        for (int i = 0; i < count; ++i) {
            QQuickItem *entry = nullptr;
            QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry),
                                              Q_ARG(int, i)));
            if (entry && entry->property("text").toString() == text) {
                QVERIFY(entry->window());
                QTest::mouseClick(entry->window(), Qt::LeftButton, {},
                                  entry->mapToScene(entry->boundingRect().center()).toPoint());
                QTRY_VERIFY(!menu->property("visible").toBool());
                return;
            }
        }
        QFAIL(qPrintable(text));
    };
    chooseRowAction(1, QStringLiteral("Insert Below"), true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(dialog->phones()->rowCount({}), 4);
    QCOMPARE(languageAt(2), QStringLiteral("eng"));
    QCOMPARE(dialog->phonemeNames().at(1).name, QStringLiteral("n"));
    QVERIFY(dialog->phonemeNames().at(2).name.isEmpty());
    chooseRowAction(2, QStringLiteral("Delete"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(dialog->phones()->rowCount({}), 3);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(note->phonemeNameSeq().edited.isEmpty());
    const auto draftPhones = dialog->phonemeNames();
    QCOMPARE(draftPhones.size(), 3);
    QCOMPARE(draftPhones.at(0).name, QStringLiteral("m"));
    QCOMPARE(draftPhones.at(1).name, QStringLiteral("n"));
    QCOMPARE(draftPhones.at(2).name, vowel.name);
    QTest::mouseClick(dialog->okButton(), Qt::LeftButton);
    QVERIFY(!dialog->isVisible());
    QCOMPARE(finished.size(), 1);
    const auto edited = note->phonemeNameSeq().edited;
    QCOMPARE(edited.size(), 3);
    QCOMPARE(edited.at(0).name, QStringLiteral("m"));
    QVERIFY(edited.at(0).isOnset);
    QCOMPARE(edited.at(1).name, QStringLiteral("n"));
    QCOMPARE(edited.at(1).language, QStringLiteral("eng"));
    QVERIFY(!edited.at(1).isOnset);
    QCOMPARE(edited.at(2).name, vowel.name);
    QVERIFY(!edited.at(2).isOnset);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);

    openEditor();
    if (QTest::currentTestFailed())
        return;
    auto *name = field(0, "phoneName");
    QVERIFY(name);
    QCOMPARE(name->property("text").toString(), QStringLiteral("m"));
    enterPhoneText(*dialog, name, QStringLiteral("n"));
    clickRowButton(0, "deletePhone");
    QCOMPARE(dialog->phones()->rowCount({}), 2);
    const auto afterCommit = runtime.documentVersion();
    QTest::mouseClick(dialog->cancelButton(), Qt::LeftButton);
    QCOMPARE(runtime.documentVersion(), afterCommit);
    QCOMPARE(note->phonemeNameSeq().edited, edited);

    openEditor();
    if (QTest::currentTestFailed())
        return;
    auto *reset = ParameterInputs::find(*dialog, "resetPhones");
    QVERIFY(reset && reset->isEnabled());
    ParameterInputs::click(*dialog, *reset);
    QVERIFY(!reset->isEnabled());
    name = field(0, "phoneName");
    QVERIFY(name);
    QCOMPARE(name->property("text").toString(), QStringLiteral("l"));
    QTest::mouseClick(dialog->okButton(), Qt::LeftButton);
    QVERIFY(note->phonemeNameSeq().edited.isEmpty());
    QCOMPARE(note->phonemeNameSeq().original, draft.phonemes.nameSeq.original);
    historyManager->undo();
    QCOMPARE(note->phonemeNameSeq().edited, edited);
    historyManager->undo();
    QVERIFY(note->phonemeNameSeq().edited.isEmpty());
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::resetPhonesStaysAvailableWhenDerivedNamesAreCleared() {
    // A route change clears the derived names but keeps the manual layer, so
    // discarding that layer must stay possible before inference regenerates.
    Note note;
    note.setLyric(QStringLiteral("la"));
    Phonemes phonemes;
    PhonemeName name;
    name.language = QStringLiteral("eng");
    name.name = QStringLiteral("l");
    name.isOnset = true;
    phonemes.nameSeq.edited.append(name);
    note.setPhonemes(phonemes);
    PhonemeEditorDialog dialog(&note, nullptr);
    dialog.show();
    QTRY_VERIFY(dialog.isVisible());
    auto *reset = ParameterInputs::find(dialog, "resetPhones");
    QVERIFY(reset);
    QVERIFY2(reset->isEnabled(),
             "the retained manual layer must be discardable when the derived names are empty");
    ParameterInputs::click(dialog, *reset);
    QVERIFY(!reset->isEnabled());
    QVERIFY(dialog.phonemeNames().isEmpty());
}
void ApplicationGuiTests::lyricSearchNavigatesTheActualEditorAndHandlesNoMatches() {
    const auto nativeFrame = appOptions->appearance()->useNativeFrame;
    appOptions->appearance()->useNativeFrame = true;
    const auto restoreFrame =
        qScopeGuard([&] { appOptions->appearance()->useNativeFrame = nativeFrame; });
    MainWindow window;
    const auto clearWindow = qScopeGuard([&] {
        documentWorkflowController->setUi(nullptr);
        trackController->setPresentationWindow(nullptr);
        Dialog::setGlobalContext(nullptr);
        Toast::setGlobalContext(nullptr);
    });
    window.resize(1100, 800);
    window.show();
    window.requestActivate();
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.project().patchClipProperties(
        commandContext(), {.id = Automation::ClipId(singingClip->id()), .length = 14000,
                           .clipLen = 14000}));
    QList<Automation::NoteDraftDto> drafts;
    for (int index = 0; index < 3; ++index) {
        Automation::NoteDraftDto note;
        note.localStart = 2000 + index * 4000;
        note.length = 480;
        note.keyIndex = 60 + index * 4;
        note.lyric = index == 0 ? QStringLiteral("other") : QStringLiteral("find-%1").arg(index);
        note.language = QStringLiteral("eng");
        drafts.append(note);
    }
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        drafts));
    QList<int> expected;
    for (const auto *note : singingClip->notes()) {
        if (note->lyric().startsWith(QStringLiteral("find")))
            expected.append(note->id());
    }
    QCOMPARE(expected.size(), 2);
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    auto *editor = window.findChild<ClipEditorView *>();
    QVERIFY(editor);
    editor->onActiveClipChanged(singingClip->id());
    QVERIFY(editor->hasActiveSingingClip());
    QVERIFY(window.setPianoRollScale(2.0, 1.0));
    auto *pianoRoll = window.findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoRoll);
    QTRY_VERIFY(pianoRoll->isVisible() && pianoRoll->width() > 0);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    bool interacted = false;
    QTimer search;
    search.setInterval(10);
    connect(&search, &QTimer::timeout, &window, [&] {
        auto *dialog = TestSupport::visibleDialogForWindow<SearchDialog>(window);
        if (!dialog)
            return;
        search.stop();
        const auto closeDialog = qScopeGuard([&] { dialog->reject(); });
        QCOMPARE(dialog->windowModality(), Qt::WindowModal);
        QVERIFY(runtime.documentBusy(before.documentId));
        auto *host = dialog->findChild<QQuickWidget *>(QStringLiteral("lyricSearch"));
        QVERIFY(host && host->rootObject());
        const auto control = [&](const char *name) {
            return host->rootObject()->findChild<QQuickItem *>(QLatin1String(name));
        };
        auto *input = control("searchQuery");
        auto *results = control("searchResults");
        auto *next = control("next");
        auto *previous = control("previous");
        QVERIFY(input && results && next && previous);
        const auto click = [&](QQuickItem *item) {
            QTest::mouseClick(host, Qt::LeftButton, {},
                              item->mapToScene(item->boundingRect().center()).toPoint());
        };
        const auto enterQuery = [&](const QString &value) {
            click(input);
            QTRY_VERIFY(input->hasActiveFocus());
            QTest::keySequence(host, QKeySequence::SelectAll);
            QTest::keyClicks(host, value);
        };
        enterQuery(QStringLiteral("find"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(results->property("count").toInt(), 2);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{expected.first()});
        const auto tickPerPixel = (pianoRoll->endTick() - pianoRoll->startTick()) / pianoRoll->width();
        QTRY_VERIFY2(qAbs(window.captureEditorViewState().pianoRoll.centerTick - 6000.0) <=
                         tickPerPixel,
                     qPrintable(QStringLiteral("Expected center 6000, visible ticks [%1, %2], tolerance %3")
                                    .arg(pianoRoll->startTick()).arg(pianoRoll->endTick()).arg(tickPerPixel)));
        const auto firstCenter = window.captureEditorViewState().pianoRoll.centerTick;
        click(next);
        QCOMPARE(results->property("currentIndex").toInt(), 1);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{expected.last()});
        QTRY_VERIFY(window.captureEditorViewState().pianoRoll.centerTick > firstCenter + 3000);
        click(previous);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{expected.first()});
        QQuickItem *second = nullptr;
        QVERIFY(QMetaObject::invokeMethod(results, "itemAtIndex",
                                         Q_RETURN_ARG(QQuickItem *, second), Q_ARG(int, 1)) &&
                second);
        click(second);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{expected.last()});
        auto *exact = control("exact");
        auto *contains = control("contains");
        auto *regex = control("regex");
        auto *caseSensitive = control("caseSensitive");
        QVERIFY(exact && contains && regex && caseSensitive);
        click(exact);
        QCOMPARE(results->property("count").toInt(), 0);
        enterQuery(QStringLiteral("find|find-1"));
        click(regex);
        QCOMPARE(results->property("count").toInt(), 1);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{expected.first()});
        click(caseSensitive);
        enterQuery(QStringLiteral("FIND-1"));
        QCOMPARE(results->property("count").toInt(), 0);
        click(caseSensitive);
        QCOMPARE(results->property("count").toInt(), 1);
        enterQuery(QStringLiteral("nd-"));
        QCOMPARE(results->property("count").toInt(), 0);
        click(contains);
        QCOMPARE(results->property("count").toInt(), 2);
        enterQuery(QStringLiteral("("));
        QCOMPARE(results->property("count").toInt(), 0);
        enterQuery(QStringLiteral("find-2"));
        QCOMPARE(results->property("count").toInt(), 1);
        QCOMPARE(appStatus->selectedNotes.get(), QList<int>{expected.last()});
        enterQuery(QStringLiteral("missing"));
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(results->property("count").toInt(), 0);
        QVERIFY(!next->isEnabled());
        QVERIFY(!previous->isEnabled());
        interacted = true;
    });
    search.start();
    clipController->onSearchLyric(&window);
    QVERIFY(interacted);
    search.stop();
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::phonemeBoundaryDragCommitsAndUndoRestoresOffsets() {
    createLyricSelection(480);
    if (QTest::currentTestFailed())
        return;
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 3);
    auto &runtime = *context->m_coreRuntime;
    QQuickWindow window;
    PhonemeItem phonemes(window.contentItem());
    phonemes.setSize({960, 100});
    phonemes.setDataContext(singingClip);
    constexpr int viewStart = 0;
    constexpr int viewEnd = 2400;
    phonemes.setTimeRange(viewStart, viewEnd);
    const auto cursor = QCursor::pos();
    const auto detach = qScopeGuard([&] {
        phonemes.setDataContext(nullptr);
        QCursor::setPos(cursor);
    });
    TestSupport::showQuickEditorWindow(window, {960, 100});
    QVERIFY(phonemes.isVisible());
    const auto phonemeTimingsReady = [&] {
        const auto pieces = singingClip->pieces();
        return !pieces.isEmpty() && taskManager->tasks().isEmpty() &&
               std::all_of(pieces.cbegin(), pieces.cend(), [](const InferPiece *piece) {
                   return !piece->dirty && (piece->state == QStringLiteral("Acoustic.Awaiting") ||
                                           piece->state == QStringLiteral("Ready"));
               });
    };
    QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
    const auto phonemeTick = [&](const Note *note, const qsizetype index) {
        return qRound(appModel->msToTick(appModel->tickToMs(note->globalStart()) +
                                         note->phonemeOffsetSeq().result().at(index)));
    };
    const auto beforeZoomedOutInput = runtime.documentVersion();
    const auto beforeZoomedOutModel = TestSupport::projectSnapshot(*appModel);
    const auto *zoomedOutNote = notes.at(1);
    QVERIFY(!zoomedOutNote->phonemeOffsetSeq().result().isEmpty());
    phonemes.setTimeRange(0, 19200);
    const auto blockedPosition =
        QPoint(qRound(phonemeTick(zoomedOutNote, 0) * phonemes.width() / 19200.0), 50);
    QVERIFY(phonemes.contains(blockedPosition));
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, blockedPosition);
    const bool startedTransaction = editSessionManager->hasActiveTransaction();
    QTest::mouseMove(&window, blockedPosition + QPoint(20, 0));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, blockedPosition + QPoint(20, 0));
    QVERIFY(!startedTransaction);
    QCOMPARE(runtime.documentVersion(), beforeZoomedOutInput);
    QCOMPARE(TestSupport::projectSnapshot(*appModel), beforeZoomedOutModel);
    phonemes.setTimeRange(viewStart, viewEnd);
    const auto positionAtTick = [&](int tick) {
        return QPoint(qRound((tick - viewStart) * phonemes.width() / double(viewEnd - viewStart)),
                      50);
    };
    const auto hoverBoundary = [&](QPoint point) {
        TestSupport::hoverWindowAtGlobal(window, window.mapToGlobal(point));
        QCOMPARE(phonemes.cursor().shape(), Qt::SizeHorCursor);
    };
    {
        const auto *note = notes.at(1);
        const auto original = note->phonemeOffsetSeq();
        const auto before = runtime.documentVersion();
        const auto press = positionAtTick(phonemeTick(note, 0));
        const auto release = press + QPoint(14, 0);
        QSignalSpy hintHidden(&phonemes, &PhonemeItem::durationHintHidden);
        enum class Interruption { HideLane, HideWindow, RemoveFromScene, ChangeClip };
        for (const auto interruption : {Interruption::HideLane, Interruption::HideWindow,
                                        Interruption::RemoveFromScene, Interruption::ChangeClip}) {
            hoverBoundary(press);
            if (QTest::currentTestFailed())
                return;
            QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, press);
            bool pressed = true;
            const auto releaseOnFailure = qScopeGuard([&] {
                if (pressed)
                    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
            });
            QVERIFY(editSessionManager->hasActiveTransaction());
            QTest::mouseMove(&window, release);
            hintHidden.clear();
            switch (interruption) {
                case Interruption::HideLane:
                    phonemes.setVisible(false);
                    break;
                case Interruption::HideWindow:
                    window.hide();
                    break;
                case Interruption::RemoveFromScene:
                    phonemes.setParentItem(nullptr);
                    break;
                case Interruption::ChangeClip:
                    phonemes.setDataContext(nullptr);
                    break;
            }
            QVERIFY(!hintHidden.isEmpty());
            QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
            pressed = false;
            QVERIFY(!editSessionManager->hasActiveTransaction());
            QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
            QCOMPARE(note->phonemeOffsetSeq().serialize(), original.serialize());
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
            phonemes.setParentItem(window.contentItem());
            phonemes.setDataContext(singingClip);
            phonemes.setVisible(true);
            if (interruption == Interruption::HideWindow) {
                TestSupport::showQuickEditorWindow(window, {960, 100});
                if (QTest::currentTestFailed())
                    return;
            }
        }
    }
    const auto dragAndUndo = [&](Note *note, const qsizetype index, const int requestedTick,
                                 const int expectedTick) {
        const auto original = note->phonemeOffsetSeq();
        const auto names = note->phonemeNameSeq().result();
        QVERIFY(!original.isEdited());
        const auto press = positionAtTick(phonemeTick(note, index));
        const auto release = positionAtTick(requestedTick);
        QVERIFY(phonemes.contains(press));
        QVERIFY(phonemes.contains(release));
        const auto before = runtime.documentVersion();
        hoverBoundary(press);
        if (QTest::currentTestFailed())
            return;
        bool pressed = true;
        const auto releaseOnFailure = qScopeGuard([&] {
            if (pressed) {
                phonemes.cancelDrag();
                QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, press);
            }
        });
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, press);
        QVERIFY(editSessionManager->hasActiveTransaction());
        QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::Phoneme);
        QMouseEvent move(QEvent::MouseMove, QPointF(release),
                         QPointF(phonemes.mapToGlobal(release)), Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&window, &move);
        QCOMPARE(note->phonemeOffsetSeq().result(), original.result());
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, release);
        pressed = false;
        QVERIFY(!editSessionManager->hasActiveTransaction());
        QCOMPARE(appStatus->currentEditObject.get(), AppStatus::EditObjectType::None);
        const auto changed = note->phonemeOffsetSeq().edited;
        QCOMPARE(changed.size(), original.result().size());
        QVERIFY2(qAbs(phonemeTick(note, index) - expectedTick) <= 2,
                 qPrintable(QStringLiteral("Phoneme tick %1, expected %2")
                                .arg(phonemeTick(note, index))
                                .arg(expectedTick)));
        for (qsizetype phone = 0; phone < changed.size(); ++phone) {
            if (phone != index)
                QCOMPARE(changed.at(phone), original.result().at(phone));
        }
        QCOMPARE(note->phonemeNameSeq().result(), names);
        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        QVERIFY(runtime.history().undo(commandContext()));
        // Rebuilding the dirty phrase is queued and can briefly leave the task list empty.
        QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
        QCOMPARE(note->phonemeOffsetSeq().result(), original.result());
        QVERIFY(!note->phonemeOffsetSeq().isEdited());
        QVERIFY(!historyManager->canUndo());
        QVERIFY(runtime.history().redo(commandContext()));
        QCOMPARE(note->phonemeOffsetSeq().edited, changed);
        QVERIFY(runtime.history().undo(commandContext()));
        QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
        QCOMPARE(note->phonemeOffsetSeq().result(), original.result());
    };
    auto *first = notes.first();
    QVERIFY(first->phonemeOffsetSeq().result().size() >= 2);
    const auto firstStart = phonemeTick(first, 0);
    const auto firstGap = phonemeTick(first, 1) - firstStart;
    QVERIFY(firstGap > 1);
    const auto movedHead = firstStart + qMin(60, firstGap / 2);
    dragAndUndo(first, 0, movedHead, movedHead);
    if (QTest::currentTestFailed())
        return;
    auto *middle = notes.at(1);
    auto *last = notes.last();
    QVERIFY(middle->phonemeOffsetSeq().result().size() >= 2);
    QVERIFY(last->phonemeOffsetSeq().result().size() >= 2);
    const auto vowel = middle->phonemeOffsetSeq().result().size() - 1;
    const auto start = phonemeTick(middle, vowel);
    dragAndUndo(middle, vowel, start + 60, start + 60);
    if (QTest::currentTestFailed())
        return;
    const auto leftBoundary = phonemeTick(middle, vowel - 1);
    dragAndUndo(middle, vowel, qMax(0, leftBoundary - 120), leftBoundary);
    if (QTest::currentTestFailed())
        return;
    const auto middleEnd = middle->globalStart() + middle->length();
    const auto rightBoundary = qMin(phonemeTick(last, 0), middleEnd);
    dragAndUndo(middle, vowel, middleEnd + 120, rightBoundary);
    if (QTest::currentTestFailed())
        return;
    const auto lastEnd = last->globalStart() + last->length();
    dragAndUndo(last, last->phonemeOffsetSeq().result().size() - 1, lastEnd + 120, lastEnd);
    if (QTest::currentTestFailed())
        return;

    // Hold the next word's manually edited onset in milliseconds while the tempo
    // changes. A fresh duration prediction can keep nearly the same offset in ticks.
    auto neighborOffsets = last->phonemeOffsetSeq().result();
    neighborOffsets.first() = qMin(neighborOffsets.first(), -80);
    QVERIFY(runtime.notes().setPhonemeOffsets(
        commandContext(), Automation::ClipId(singingClip->id()), Automation::NoteId(last->id()),
        neighborOffsets));
    QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
    const auto boundaryBeforeTempoChange = qMin(phonemeTick(last, 0), middleEnd);
    QVERIFY(runtime.timeline().setTempo(commandContext(), 0, 180));
    QTRY_VERIFY_WITH_TIMEOUT(phonemeTimingsReady(), 15000);
    QCOMPARE(last->phonemeOffsetSeq().edited, neighborOffsets);
    historyManager->reset();
    const auto changedRightBoundary = qMin(phonemeTick(last, 0), middleEnd);
    QVERIFY(changedRightBoundary != boundaryBeforeTempoChange);
    dragAndUndo(middle, vowel, middleEnd + 120, changedRightBoundary);
}

void ApplicationGuiTests::quickPhonemePlayheadStaysClippedAfterMovingToAnotherWindow() {
    QQuickWindow first, second;
    const QColor outside(12, 44, 76);
    for (auto *window : {&first, &second}) {
        window->resize(240, 64);
        window->setColor(outside);
    }
    PhonemeItem lane;
    lane.setPosition(QPointF(24, 8));
    lane.setSize({192, 40});
    lane.setTimeRange(0, 192);
    lane.setFillColor(Qt::black);
    lane.setPositionLineColor(Qt::white);
    lane.setLastPosition(-1000);
    lane.setPlaybackPosition(0);
    for (auto *window : {&first, &second}) {
        lane.setParentItem(window->contentItem());
        window->create();
        const auto image = window->grabWindow();
        QVERIFY(!image.isNull());
        const qreal dpr = window->effectiveDevicePixelRatio();
        const int edge = qRound(24 * dpr);
        const int row = qRound(20 * dpr);
        QCOMPARE(image.pixelColor(edge - 1, row), outside);
        QVERIFY(image.pixelColor(edge, row).red() > 50);
        QCOMPARE(image.pixelColor(edge + 3, row), QColor(Qt::black));
        if (window == &second) {
            lane.setVisible(false);
            lane.setTimeRange(96, 96);
            lane.setPlaybackPosition(96);
            lane.setTimeRange(0, 192);
            lane.setVisible(true);
            const auto afterSeek = window->grabWindow();
            QCOMPARE(afterSeek.size(), image.size());
            QCOMPARE(afterSeek.pixelColor(edge, row), QColor(Qt::black));
            QVERIFY(afterSeek.pixelColor(qRound(120 * dpr), row).red() > 50);
            QCOMPARE(afterSeek.pixelColor(edge - 1, row), outside);
        }
        lane.setParentItem(nullptr);
        window->releaseResources();
    }
}

void ApplicationGuiTests::phonemeWaveformsLoadAndDiscardResultsAfterChangingClips() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    inferController->startPendingAcousticInference();
    QTRY_VERIFY_WITH_TIMEOUT(std::all_of(singingClip->pieces().cbegin(),
                                         singingClip->pieces().cend(),
                                         [](const InferPiece *piece) {
                                             return piece->acousticInferStatus == Success;
                                         }) &&
                                 taskManager->tasks().isEmpty(),
                             15000);
    const auto pieces = singingClip->pieces();
    QVERIFY(!pieces.isEmpty());
    QVERIFY(!pieces.first()->audioPath.isEmpty());
    const auto pieceId = pieces.first()->id();
    auto &runtime = *context->m_coreRuntime;
    const auto initialVersion = runtime.documentVersion();
    const auto originalModel = TestSupport::projectSnapshot(*context->m_appModel);
    QQuickWindow window;
    PhonemeItem phonemes(window.contentItem());
    phonemes.setSize({960, 100});
    phonemes.setTimeRange(0, 1920);
    phonemes.setWaveformColor(QColor(14, 231, 107));
    QSignalSpy loaded(&phonemes, &PhonemeItem::waveformReady);
    phonemes.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { phonemes.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(window, {960, 100});
    QTRY_VERIFY_WITH_TIMEOUT(std::any_of(loaded.cbegin(), loaded.cend(),
                                         [pieceId](const auto &arguments) {
                                             return arguments.first().toInt() == pieceId;
                                         }),
                             10000);
    auto *pool = QThreadPool::globalInstance();
    QVERIFY(pool->waitForDone(5000));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    const auto waveformVisible = [&] {
        const auto image = TestSupport::grabQuickItem(window, phonemes);
        const QColor waveformColor(14, 231, 107);
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixelColor(x, y) == waveformColor)
                    return true;
            }
        }
        return false;
    };
    QVERIFY(waveformVisible());
    QCOMPARE(runtime.documentVersion(), initialVersion);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    int waveformEnd = 0;
    for (const auto *piece : pieces) {
        waveformEnd = qMax(waveformEnd, singingClip->start() +
                                            piece->localEndTick(context->m_appModel->timeline()));
    }
    const int laterTick = waveformEnd + 480;
    QVERIFY(runtime.timeline().setTempo(commandContext(), laterTick, 180));
    QCOMPARE(runtime.documentVersion().revision, initialVersion.revision + 1);
    QCOMPARE(singingClip->pieces(), pieces);
    QVERIFY(waveformVisible());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QVERIFY(waveformVisible());
    const auto before = runtime.documentVersion();
    const auto *undoEntry = historyManager->nextUndoEntry();
    phonemes.setTimeRange(laterTick, laterTick + 1920);
    QVERIFY(!waveformVisible());
    phonemes.setTimeRange(0, 1920);
    QVERIFY(waveformVisible());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);
    const auto completedLoads = loaded.count();
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    phonemes.setDataContext(nullptr);

    const auto previousMaximum = pool->maxThreadCount();
    QSemaphore workerStarted;
    QSemaphore releaseWorker;
    pool->setMaxThreadCount(1);
    const auto restorePool = qScopeGuard([&] {
        releaseWorker.release();
        pool->waitForDone();
        pool->setMaxThreadCount(previousMaximum);
    });
    pool->start([&] {
        workerStarted.release();
        releaseWorker.acquire();
    });
    QVERIFY(workerStarted.tryAcquire(1, 5000));
    phonemes.setDataContext(singingClip);
    phonemes.setDataContext(nullptr);
    releaseWorker.release();
    QVERIFY(pool->waitForDone(5000));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(loaded.count(), completedLoads);

    QTemporaryDir waveFiles;
    QVERIFY(waveFiles.isValid());
    QVector<float> transients(51203, 0.0f);
    for (int group = 0; group < 40; ++group) {
        transients[group * 1280 + 1278] = 0.75f;
        transients[group * 1280 + 1279] = -0.75f;
    }
    const auto transientPath = waveFiles.filePath(QStringLiteral("transients.wav"));
    QVERIFY(TestSupport::writeWave(transientPath, transients));
    QStringList originalPaths;
    for (auto *piece : pieces) {
        originalPaths.append(piece->audioPath);
        piece->audioPath = transientPath;
    }
    const auto restorePaths = qScopeGuard([&] {
        phonemes.setDataContext(nullptr);
        for (qsizetype index = 0; index < pieces.size(); ++index)
            pieces.at(index)->audioPath = originalPaths.at(index);
    });
    loaded.clear();
    phonemes.setTimeRange(0, 1920);
    phonemes.setDataContext(singingClip);
    QTRY_VERIFY_WITH_TIMEOUT(std::any_of(loaded.cbegin(), loaded.cend(),
                                         [pieceId](const auto &arguments) {
                                             return arguments.first().toInt() == pieceId;
                                         }),
                             10000);
    QVERIFY(pool->waitForDone(5000));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    const auto transientWaveform = TestSupport::grabQuickItem(window, phonemes);
    QRect peakBounds;
    for (int y = 0; y < transientWaveform.height(); ++y) {
        for (int x = 0; x < transientWaveform.width(); ++x) {
            if (transientWaveform.pixelColor(x, y) == QColor(14, 231, 107))
                peakBounds |= QRect(x, y, 1, 1);
        }
    }
    QVERIFY2(peakBounds.height() > transientWaveform.height() / 2,
             qPrintable(QStringLiteral("Transient waveform lost: peaks %1x%2, image %3x%4")
                            .arg(peakBounds.width())
                            .arg(peakBounds.height())
                            .arg(transientWaveform.width())
                            .arg(transientWaveform.height())));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoEntry);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!editSessionManager->hasActiveTransaction());
}

void ApplicationGuiTests::movingLyricsBackwardUsesTheSelectedWordRange_data() {
    QTest::addColumn<bool>("contiguous");
    QTest::newRow("shift-complete-word-bundles") << true;
    QTest::newRow("noncontiguous-selection-is-disabled") << false;
}

void ApplicationGuiTests::movingLyricsBackwardUsesTheSelectedWordRange() {
    QFETCH(bool, contiguous);
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    QList<Automation::NoteDraftDto> drafts;
    for (int index = 0; index < 5; ++index) {
        Automation::NoteDraftDto draft;
        draft.localStart = index * 480;
        draft.length = 480;
        draft.keyIndex = 60;
        draft.lyric = QStringLiteral("word-%1").arg(index);
        draft.language = index % 2 == 0 ? QStringLiteral("cmn") : QStringLiteral("eng");
        draft.pronunciation.original = QStringLiteral("original-%1").arg(index);
        draft.pronunciation.edited = QStringLiteral("edited-%1").arg(index);
        draft.pronunciationCandidates = {QStringLiteral("candidate-%1").arg(index)};
        PhonemeName consonant;
        consonant.language = draft.language;
        consonant.name = QStringLiteral("l");
        PhonemeName vowel;
        vowel.language = draft.language;
        vowel.name = QStringLiteral("a");
        vowel.isOnset = true;
        draft.phonemes.nameSeq.original = {consonant, vowel};
        consonant.name = QStringLiteral("m");
        draft.phonemes.nameSeq.edited = {consonant, vowel};
        draft.phonemes.offsetSeq.original = {0, 80};
        draft.phonemes.offsetSeq.edited = {0, 60};
        drafts.append(draft);
    }
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()),
                                        drafts));
    const auto notes = singingClip->notes().toList();
    QCOMPARE(notes.size(), 5);
    TestSupport::PianoRollWindow pianoWindow;
    auto &pianoRoll = pianoWindow.view();
    pianoRoll.setDataContext(singingClip);
    const auto detach = qScopeGuard([&] { pianoRoll.setDataContext(nullptr); });
    TestSupport::showQuickEditorWindow(pianoWindow, {960, 600});
    QVERIFY(pianoRoll.setViewScale(1.0, 1.0));
    QVERIFY(pianoRoll.centerAt(1920, 60));
    auto *canvas = pianoRoll.findChild<PianoRollCanvasItem *>();
    QVERIFY(canvas);
    appStatus->selectedNotes = QList<int>{notes.at(contiguous ? 2 : 3)->id(), notes.at(1)->id()};
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto point = TestSupport::pianoPoint(*canvas, singingClip->start() + 720, 60);
    TestSupport::requestPianoMenu(*canvas, point);
    const auto close = qScopeGuard(TestSupport::dismissEditorContextMenu);
    QQuickItem *menu = nullptr;
    QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
    auto *shift = TestSupport::editorContextAction(
        *menu, PianoRollContextMenuController::tr("Move Lyrics Backward"));
    QVERIFY(shift);
    QCOMPARE(shift->isEnabled(), contiguous);
    if (contiguous)
        TestSupport::clickEditorContextAction(shift);
    else
        TestSupport::dismissEditorContextMenu();
    if (!contiguous) {
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        return;
    }
    QTRY_COMPARE(runtime.documentVersion().revision, before.revision + 1);
    QCOMPARE(notes.first()->lyric(), drafts.first().lyric);
    QCOMPARE(notes.first()->phonemes().nameSeq.edited, drafts.first().phonemes.nameSeq.edited);
    QCOMPARE(notes.at(1)->lyric(), QStringLiteral("-"));
    QCOMPARE(notes.at(2)->lyric(), QStringLiteral("-"));
    for (int index = 1; index < notes.size(); ++index) {
        const auto *note = notes.at(index);
        QVERIFY(!note->phonemeNameSeq().isEdited());
        QVERIFY(!note->phonemeOffsetSeq().isEdited());
        if (index >= 3) {
            const auto &source = drafts.at(index - 2);
            QCOMPARE(note->lyric(), source.lyric);
            QCOMPARE(note->language(), source.language);
            // G2P regenerates the original pronunciation; word edits carry the manual override.
            QCOMPARE(note->pronunciation().result(), source.pronunciation.result());
            QCOMPARE(note->pronunciation().edited, source.pronunciation.edited);
            QCOMPARE(note->pronCandidates(), source.pronunciationCandidates);
        } else {
            QVERIFY(note->pronunciation().edited.isEmpty());
            QVERIFY(note->pronCandidates().isEmpty());
        }
    }
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(runtime.history().redo(commandContext()));
    QCOMPARE(notes.last()->lyric(), drafts.at(2).lyric);
}
