#include "tst_application_gui.h"
#include "../TestSupport/LyricRuleItems.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/FillLyric/Controls/CellList.h"
#include "Modules/FillLyric/Controls/LyricCell.h"
#include "LyricInput.h"
#include "Modules/FillLyric/LangCommon.h"
#include "Modules/FillLyric/LyricTab.h"
#include "Modules/FillLyric/Utils/G2pService.h"
#include "Modules/FillLyric/Views/SplitterConfigTab.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "../TestSupport/QuickPianoCoordinates.h"

#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QPointer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QWheelEvent>
#include <QWindow>
#include <QImage>
#include <QtTest/QTest>

#include <algorithm>

namespace {
    QString lyricCommand(bool importing) {
        return LyricDialog::tr(importing ? "&Import" : "&Cancel").remove(u'&');
    }

    bool canImport(LyricDialog &dialog) {
        auto *button = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                                   QAccessible::Button, lyricCommand(true));
        return button && !button->state().disabled;
    }

    void answerPreviewQuestion(LyricDialog &owner, bool yes) {
        QPointer<MessageDialog> prompt;
        QTRY_VERIFY(prompt = TestSupport::visibleDialogForWindow<MessageDialog>(owner));
        const auto cleanup = qScopeGuard([&] {
            if (prompt && prompt->isVisible())
                prompt->reject();
        });
        QCOMPARE(prompt->modality(), Qt::WindowModal);
        auto label = QCoreApplication::translate("QPlatformTheme", yes ? "&Yes" : "&No");
        QVERIFY(TestSupport::clickDialogButton(*prompt, label.remove(u'&')));
        QTRY_VERIFY(!prompt || !prompt->isVisible());
        QTRY_VERIFY(owner.isActive());
    }

    void splitIntoPreview(LyricDialog &dialog, const QString &lyric, const int splitMode,
                          const bool singleWord = false) {
        auto *base = dialog.findChild<FillLyric::LyricInputItem *>();
        QVERIFY(base);
        auto *text = LyricInput::item(base, QStringLiteral("lyricInput"));
        auto *previewButton = LyricInput::item(base, QStringLiteral("lyricToPreview"));
        auto *mode = LyricInput::item(base, QStringLiteral("lyricSplitMode"));
        auto *splitters = LyricInput::item(base, QStringLiteral("lyricSplitters"));
        QVERIFY(text && previewButton && mode && splitters);
        LyricInput::choose(base, mode, splitMode);
        QCOMPARE(mode->property("currentIndex").toInt(), splitMode);
        QCOMPARE(splitters->isVisible(), splitMode == FillLyric::Custom);
        if (splitMode == FillLyric::Custom) {
            LyricInput::paste(base, splitters, QStringLiteral(";"));
            if (QTest::currentTestFailed())
                return;
        }
        const auto input =
            singleWord ? lyric
            : splitMode == FillLyric::ByChar
                ? QStringLiteral("la")
                : lyric +
                      (splitMode == FillLyric::Custom ? QStringLiteral(";") : QStringLiteral(" ")) +
                      lyric;
        LyricInput::paste(base, text, input);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(base->lyricText(), input);
        LyricInput::click(base, previewButton);
        if (QTest::currentTestFailed())
            return;
        answerPreviewQuestion(dialog, true);
        if (QTest::currentTestFailed())
            return;
        auto *preview = dialog.findChild<FillLyric::LyricWrapView *>();
        QVERIFY(preview);
        QCOMPARE(preview->cellLists().size(), 1);
        const auto cells = preview->cellLists().first()->m_cells;
        QCOMPARE(cells.size(), singleWord ? 1 : 2);
        QCOMPARE(cells.first()->lyric(),
                 splitMode == FillLyric::ByChar ? QStringLiteral("l") : lyric);
        if (!singleWord)
            QCOMPARE(cells.at(1)->lyric(),
                     splitMode == FillLyric::ByChar ? QStringLiteral("a") : lyric);
        if (splitMode != FillLyric::ByChar) {
            QVERIFY(!cells.first()->syllable().isEmpty());
            QVERIFY2(!cells.first()->note()->g2pId.isEmpty() &&
                         cells.first()->note()->g2pId != QLatin1String(kUnknownG2pId),
                     "Preview must contain a successful language-service result");
        }
        if (singleWord) {
            const auto output = dialog.exportLangNotes();
            QCOMPARE(output.langNotes.size(), 1);
            QCOMPARE(output.langNotes.first().lyric, lyric);
            return;
        }

        auto *second = cells.at(1);
        const auto position = preview->mapContentToView(second->lyricRect().center());
        QVERIFY(preview->viewportRect().contains(position));
        const auto scenePos = preview->mapToScene(position).toPoint();
        auto *window = preview->window();
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, scenePos);
        QQuickItem *editor = nullptr;
        QTRY_VERIFY((editor = LyricInput::item(preview, QStringLiteral("lyricCellText"))) &&
                    editor->hasActiveFocus());
        LyricInput::paste(preview, editor, QStringLiteral("-"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(second->lyric(), QStringLiteral("-"));
        const auto output = dialog.exportLangNotes();
        QCOMPARE(output.langNotes.size(), 2);
        QCOMPARE(output.langNotes.at(1).lyric, QStringLiteral("-"));
    }

    void runRulePreview(LyricDialog &dialog, QString &output) {
        using TestSupport::lyricRuleControl;
        TestSupport::selectLyricRuleTab(dialog.formItem(), LyricDialog::tr("Test"));
        if (QTest::currentTestFailed())
            return;
        QQuickItem *page = nullptr;
        QTRY_VERIFY((page = lyricRuleControl(dialog.formItem(), QStringLiteral("RuleTestTab"))) &&
                    page->isVisible());
        auto *input = lyricRuleControl(page, QStringLiteral("testInputEdit"));
        auto *result = lyricRuleControl(page, QStringLiteral("testSplitOutput"));
        auto *run = lyricRuleControl(page, QStringLiteral("runLyricRuleTest"));
        QVERIFY(input && result && run);
        const QString sample = QStringLiteral("lala");
        if (input->property("text").toString() != sample) {
            TestSupport::typeLyricRuleText(input, sample);
            if (QTest::currentTestFailed())
                return;
        }
        TestSupport::clickLyricRuleControl(run);
        QVERIFY(result->property("readOnly").toBool());
        output = result->property("text").toString();
        QVERIFY(!output.isEmpty());
    }
}

void ApplicationGuiTests::createLyricSelection(const int firstTick, const bool includeSlur) {
    QTRY_COMPARE(appStatus->languageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
    QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
    QTRY_COMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
    QVERIFY(!TestSupport::fixtureLanguage().isEmpty());
    QVERIFY(!TestSupport::fixtureLyric().isEmpty());
    SingerInfo singer;
    for (const auto &package : packageManager->installedPackages().successfulPackages) {
        for (const auto &candidate : package.singers()) {
            if (candidate.singerId() == TestSupport::fixtureSingerId())
                singer = candidate;
        }
    }
    QVERIFY2(!singer.isEmpty(), "The configured fixture singer must be installed");
    QVERIFY(!singer.speakers().isEmpty());
    createPianoRollProject();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.parameters().selectClipSingleSpeaker(commandContext(),
                                                         Automation::ClipId(singingClip->id()),
                                                         singer, singer.speakers().first()));
    QList<Automation::NoteDraftDto> notes;
    for (int index = 0; index < 3; ++index) {
        Automation::NoteDraftDto note;
        note.localStart = firstTick + index * 480;
        note.length = 480;
        note.keyIndex = 60;
        note.lyric = includeSlur && index == 1 ? QStringLiteral("-") : TestSupport::fixtureLyric();
        note.language = TestSupport::fixtureLanguage();
        notes.append(note);
    }
    const auto inserted =
        runtime.notes().insertNotes(commandContext(), Automation::ClipId(singingClip->id()), notes);
    QVERIFY(inserted);
    QCOMPARE(singingClip->notes().count(), 3);
    QList<int> selected;
    for (const auto *note : singingClip->notes()) {
        if (includeSlur || selected.size() < 2)
            selected.append(note->id());
    }
    appStatus->selectedNotes = selected;
    QTRY_VERIFY_WITH_TIMEOUT(
        !singingClip->pieces().isEmpty() &&
            std::all_of(singingClip->pieces().cbegin(), singingClip->pieces().cend(),
                        [](const InferPiece *piece) {
                            return piece->state == QStringLiteral("Acoustic.Awaiting") ||
                                   piece->state == QStringLiteral("Ready");
                        }) &&
            taskManager->tasks().isEmpty(),
        15000);
    historyManager->reset();
}

void ApplicationGuiTests::fillLyricInputsCommitOrCancel_data() {
    QTest::addColumn<bool>("accept");
    QTest::addColumn<bool>("fromLrc");
    QTest::addColumn<int>("splitMode");
    QTest::addColumn<bool>("preserveSlurs");
    QTest::newRow("preview-import") << true << false << int(FillLyric::Auto) << false;
    QTest::newRow("lrc-with-folded-preview") << true << true << int(FillLyric::Auto) << false;
    QTest::newRow("by-character-import") << true << false << int(FillLyric::ByChar) << false;
    QTest::newRow("custom-splitter-import") << true << false << int(FillLyric::Custom) << false;
    QTest::newRow("custom-splitter-cancel") << false << false << int(FillLyric::Custom) << false;
    QTest::newRow("short-input-preserves-slur-and-remaining-note")
        << true << false << int(FillLyric::Auto) << true;
}

void ApplicationGuiTests::fillLyricInputsCommitOrCancel() {
    QFETCH(bool, accept);
    QFETCH(bool, fromLrc);
    QFETCH(int, splitMode);
    QFETCH(bool, preserveSlurs);
    createLyricSelection(0, preserveSlurs);
    if (QTest::currentTestFailed())
        return;
    QWindow owner;
    QWindow *dialogOwner = &owner;
    const bool verifyPreviewTheme = accept && !fromLrc && splitMode == FillLyric::Auto &&
                                    !preserveSlurs;
    if (verifyPreviewTheme) {
        openPianoRoll();
        if (QTest::currentTestFailed())
            return;
        dialogOwner = pianoWindow.get();
    } else {
        owner.resize(900, 500);
        owner.show();
    }
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    auto settings = original;
    settings.baseVisible = true;
    settings.extensionVisible = true;
    settings.skipSlur = preserveSlurs;
    settings.splitMode = FillLyric::Auto;
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto lrcPath = files.filePath(QStringLiteral("lyrics.lrc"));
    if (fromLrc) {
        QFile file(lrcPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        const auto contents = (QStringLiteral("[ar:Fixture]\n[00:01.00]") +
                               TestSupport::fixtureLyric() + QStringLiteral("\n[00:02.00]-\n"))
                                  .toUtf8();
        QCOMPARE(file.write(contents), contents.size());
    }
    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    const auto before = runtime.documentVersion();
    const auto selected = appStatus->selectedNotes.get();
    const auto contentBeforeDialog = TestSupport::projectSnapshot(*context->m_appModel);
    QHash<int, QString> originalLyrics;
    for (const auto *note : singingClip->notes())
        originalLyrics.insert(note->id(), note->lyric());
    const auto inputLyric = preserveSlurs ? QStringLiteral("hello") : TestSupport::fixtureLyric();
    bool completed = false;
    const auto verifyCompletion = [&](int result) {
        completed = true;
        QCOMPARE(result, int(accept ? QuickFormDialog::Accepted : QuickFormDialog::Rejected));
        auto expectedVersion = before;
        if (accept)
            ++expectedVersion.revision;
        QCOMPARE(runtime.documentVersion(), expectedVersion);

        QCOMPARE(singingClip->notes().count(), 3);
        const auto firstLyric = splitMode == FillLyric::ByChar ? QStringLiteral("l") : inputLyric;
        for (const auto *note : singingClip->notes()) {
            const bool replaced =
                selected.contains(note->id()) && (!preserveSlurs || note->id() == selected.first());
            const auto expected = !accept || !replaced           ? originalLyrics.value(note->id())
                                  : note->id() == selected.at(1) ? QStringLiteral("-")
                                                                 : firstLyric;
            QCOMPARE(note->lyric(), expected);
        }
        if (accept) {
            const auto committed = TestSupport::projectSnapshot(*context->m_appModel);
            QVERIFY(historyManager->canUndo());
            historyManager->undo();
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDialog);
            QVERIFY(!historyManager->canUndo());
            QVERIFY(historyManager->canRedo());
            historyManager->redo();
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), committed);
        } else {
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDialog);
            QVERIFY(!historyManager->canUndo());
        }
    };
    QObject completionObserver;
    TestSupport::ModalDialogResponse<LyricDialog> operateDialog([&](LyricDialog &shown) {
        auto *dialog = &shown;
        QCOMPARE(dialog->transientParent(), dialogOwner);
        for (const auto source : {Automation::InvocationSource::PublicJsonRpc,
                                  Automation::InvocationSource::PublicTaskContinuation}) {
            const auto replacement = runtime.documents().commitNewDocument(
                {.expected = before, .source = source},
                Automation::DocumentAutomationFacade::newDocumentDraft(false));
            QVERIFY(!replacement);
            QCOMPARE(replacement.getError().code, Automation::AutomationErrorCode::Busy);
        }
        if (fromLrc) {
            auto *base = dialog->findChild<FillLyric::LyricInputItem *>();
            QVERIFY(base);
            auto *input = LyricInput::item(base, QStringLiteral("lyricInput"));
            auto *importLrc = LyricInput::item(base, QStringLiteral("lyricImportLrc"));
            auto *foldPreview = LyricInput::item(base, QStringLiteral("lyricTogglePreview"));
            QVERIFY(input && importLrc && foldPreview);
            const auto originalText = base->lyricText();
            for (const bool chooseFile : {false, true}) {
                bool chosen = false;
                TestSupport::FilePickerResponse chooseLrc([&](QQuickWindow &picker) {
                    QCOMPARE(picker.transientParent(), dialog);
                    if (chooseFile) {
                        TestSupport::enterFilePath(picker, lrcPath);
                    } else {
                        QTest::keyClick(&picker, Qt::Key_Escape);
                    }
                    chosen = true;
                });
                LyricInput::click(base, importLrc);
                QTRY_VERIFY(chosen);
                QTRY_COMPARE(base->lyricText(),
                             chooseFile ? TestSupport::fixtureLyric() + QStringLiteral("\n-")
                                        : originalText);
                QCOMPARE(runtime.documentVersion(), before);
                QVERIFY(!historyManager->canUndo());
            }
            const auto textBeforeZoom = base->lyricText();
            const auto fontSize = base->fontSize();
            const auto position = input->mapToScene(input->boundingRect().center()).toPoint();
            const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
                QWheelEvent event(position, dialog->mapToGlobal(position), QPoint(), QPoint(0, delta),
                                  Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
                QApplication::sendEvent(dialog, &event);
            };
            wheel(240, Qt::ControlModifier);
            QCOMPARE(base->fontSize(), fontSize + 2.0);
            const auto zoomed = runtime.settings().getSettings();
            QVERIFY(zoomed);
            QCOMPARE(zoomed.get().fillLyric.textEditFontSize, fontSize + 2.0);
            AppOptions reopened;
            QCOMPARE(reopened.fillLyric()->textEditFontSize, fontSize + 2.0);
            wheel(-120, Qt::NoModifier);
            QCOMPARE(base->fontSize(), fontSize + 2.0);
            QCOMPARE(base->lyricText(), textBeforeZoom);
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
            LyricInput::click(base, foldPreview);
            auto *preview = dialog->findChild<FillLyric::LyricWrapView *>();
            QVERIFY(preview && !preview->isVisible());
            const auto updated = runtime.settings().getSettings();
            QVERIFY(updated);
            QVERIFY(!updated.get().fillLyric.extensionVisible);
        } else {
            splitIntoPreview(*dialog, inputLyric, splitMode, preserveSlurs);
            if (QTest::currentTestFailed())
                return;
            if (verifyPreviewTheme) {
                auto *preview = dialog->findChild<FillLyric::LyricWrapView *>();
                QVERIFY(preview && preview->isVisible());
                auto *theme = ThemeManager::instance();
                const auto originalTheme = theme->currentThemeId();
                const auto restoreTheme =
                    qScopeGuard([&] { QVERIFY(theme->applyTheme(originalTheme)); });
                QImage previousCell;
                for (const auto &id : {QStringLiteral("lite-light"), QStringLiteral("lite-dark")}) {
                    QVERIFY(theme->applyTheme(id));
                    static const QRegularExpression styleProperty(QStringLiteral(R"(\bqproperty-([\w]+)\s*:)"));
                    auto declarations = styleProperty.globalMatch(theme->lyricStyleSheet());
                    QVERIFY(declarations.hasNext());
                    while (declarations.hasNext()) {
                        const auto name = declarations.next().captured(1).toLatin1();
                        QVERIFY2(!preview->property(name.constData()).toStringList().isEmpty(), name.constData());
                    }
                    const auto output = dialog->exportLangNotes().langNotes;
                    QCOMPARE(output.size(), 2);
                    QCOMPARE(output.first().lyric, inputLyric);
                    QCOMPARE(output.last().lyric, QStringLiteral("-"));

                    const auto bounds = preview->cellLists().first()->m_cells.first()->lyricRect();
                    const auto cellRect =
                        QRectF(preview->mapContentToView(bounds.topLeft()), bounds.size())
                            .intersected(preview->viewportRect());
                    const auto frame = TestSupport::grabQuickItem(*dialog, *preview);
                    QVERIFY(!frame.isNull() && !cellRect.isEmpty());
                    const qreal scale = qreal(frame.width()) / preview->width();
                    const auto blank = preview->viewportRect().bottomRight() - QPointF(12, 10);
                    const auto background = theme->semanticColor(QStringLiteral("surface.input"));
                    QCOMPARE(frame.pixelColor((blank * scale).toPoint()).rgb(), background.rgb());
                    const auto cell = frame.copy(
                        QRectF(cellRect.topLeft() * scale, cellRect.size() * scale).toAlignedRect());
                    if (!previousCell.isNull())
                        QVERIFY(cell != previousCell);
                    previousCell = cell;
                }
            }
        }
        if (QTest::currentTestFailed())
            return;
        const auto updatedSettings = runtime.settings().getSettings();
        QVERIFY(updatedSettings);
        QCOMPARE(updatedSettings.get().fillLyric.splitMode, splitMode);
        AppOptions reopened;
        QCOMPARE(reopened.fillLyric()->splitMode, splitMode);
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDialog);
        // The edit has committed at finished, before queued inference writeback changes the model.
        connect(dialog, &QuickFormDialog::finished, &completionObserver, verifyCompletion);
        QVERIFY(TestSupport::clickDialogButton(*dialog, lyricCommand(accept)));
    });
    clipController->onFillLyric(dialogOwner);
    QTRY_VERIFY(completed && !TestSupport::visibleDialogForWindow<LyricDialog>(*dialogOwner));
}

void ApplicationGuiTests::declaredWordStateSurvivesTheInitialPreview() {
    // Opening the dialog rebuilds the preview from the selected notes. A language
    // a note already declares and the pronunciation it edited are user state, so
    // the rebuild must neither re-detect the language nor drop the edit.
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    auto settings = original;
    settings.baseVisible = true;
    settings.extensionVisible = true;
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    QList<Note *> notes;
    for (auto *note : singingClip->notes()) {
        note->setLanguage(QStringLiteral("eng"));
        note->setPronunciation(Note::Edited, QStringLiteral("laa"));
        notes.append(note);
    }
    auto languageContext = std::make_shared<FillLyric::LyricLanguageContext>(
        QStringList{QStringLiteral("cmn"), QStringLiteral("eng")}, QStringLiteral("cmn"),
        QString());
    LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(), languageContext);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    dialog.setLangNotes();
    if (QTest::currentTestFailed())
        return;
    const auto exported = dialog.exportLangNotes().langNotes;
    QVERIFY(!exported.isEmpty());
    QCOMPARE(exported.first().language, QStringLiteral("eng"));
    QCOMPARE(exported.first().syllableRevised, QStringLiteral("laa"));
    QVERIFY(TestSupport::clickDialogButton(dialog, lyricCommand(false)));
}

void ApplicationGuiTests::speakerChangesWhileTheLyricDialogIsOpenKeepEdits_data() {
    QTest::addColumn<bool>("mixWeightOnly");
    QTest::newRow("speaker-only") << false;
    QTest::newRow("fixed-mix-weight") << true;
}

void ApplicationGuiTests::speakerChangesWhileTheLyricDialogIsOpenKeepEdits() {
    QFETCH(bool, mixWeightOnly);
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto singer = singingClip->singerInfo();
    if (singer.speakers().size() < 2)
        QSKIP("The selected voicebank needs two speakers for speaker changes");
    const auto first = singer.speakers().first();
    const auto second = singer.speakers().at(1);
    SpeakerMixModel::SpeakerMixData mix;
    if (mixWeightOnly) {
        mix.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
        mix.sources = {{first}, {second}};
        mix.fixedWeights = {0.3};
        QVERIFY(runtime.parameters().applyClipSpeakerMix(
            commandContext(), Automation::ClipId(singingClip->id()), singer, first, mix));
    }
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    auto settings = original;
    settings.baseVisible = true;
    settings.extensionVisible = true;
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    QList<Note *> notes;
    QList<Note::WordProperties> before;
    for (auto *note : singingClip->notes()) {
        notes.append(note);
        before.append(Note::WordProperties::fromNote(*note));
    }
    auto languageContext = std::make_shared<FillLyric::LyricLanguageContext>(
        singer.conversionLanguages(), singingClip->fallbackLanguage(), QString());
    LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(), languageContext);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    splitIntoPreview(dialog, TestSupport::fixtureLyric(), FillLyric::Auto);
    if (QTest::currentTestFailed())
        return;
    auto *base = dialog.findChild<FillLyric::LyricInputItem *>();
    auto *input = LyricInput::item(base, QStringLiteral("lyricInput"));
    QVERIFY(base && input);
    const auto typedLyrics = QStringLiteral("la la unsaved");
    LyricInput::paste(base, input, typedLyrics);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(base->lyricText(), typedLyrics);
    const auto contextBefore = singingClip->effectiveVoiceContext();
    QSignalSpy voiceChanges(singingClip, &SingingClip::voiceContextChanged);
    QSignalSpy rejected(&dialog, &QuickFormDialog::rejected);
    QVERIFY(voiceChanges.isValid() && rejected.isValid());

    if (mixWeightOnly) {
        mix.fixedWeights = {0.7};
        QVERIFY(runtime.parameters().replaceClipSpeakerMix(
            commandContext(), Automation::ClipId(singingClip->id()), mix));
        QCOMPARE(singingClip->speakerMixData().fixedWeights, QVector<double>{0.7});
        QVERIFY(singingClip->speakerInfo() == contextBefore.speaker);
    } else {
        QVERIFY(runtime.parameters().selectClipSingleSpeaker(
            commandContext(), Automation::ClipId(singingClip->id()), singer, second));
        QCOMPARE(singingClip->speakerId(), second.id());
        QVERIFY(singingClip->speakerInfo() != contextBefore.speaker);
    }
    QVERIFY(!voiceChanges.isEmpty());
    QVERIFY(singingClip->singerInfo() == contextBefore.singer);
    QCoreApplication::processEvents();
    QVERIFY2(dialog.isVisible(), "Speaker changes must not discard the open lyric editor");
    QVERIFY(rejected.isEmpty());
    QCOMPARE(base->lyricText(), typedLyrics);
    auto *preview = dialog.findChild<FillLyric::LyricWrapView *>();
    QVERIFY(preview && preview->isVisible());
    const auto output = dialog.exportLangNotes();
    QCOMPARE(output.langNotes.size(), 2);
    QCOMPARE(output.langNotes.first().lyric, TestSupport::fixtureLyric());
    QCOMPARE(output.langNotes.at(1).lyric, QStringLiteral("-"));
    QTRY_VERIFY(canImport(dialog));
    for (int index = 0; index < notes.size(); ++index) {
        const auto after = Note::WordProperties::fromNote(*notes.at(index));
        const auto &expected = before.at(index);
        QCOMPARE(after.lyric, expected.lyric);
        QCOMPARE(after.language, expected.language);
        QCOMPARE(Pronunciation::serialize(after.pronunciation),
                 Pronunciation::serialize(expected.pronunciation));
        QCOMPARE(after.pronCandidates, expected.pronCandidates);
        QCOMPARE(after.phonemes.serialize(), expected.phonemes.serialize());
    }
    QVERIFY(TestSupport::clickDialogButton(dialog, lyricCommand(false)));
}

void ApplicationGuiTests::voiceContextChangeWhileTheDialogIsOpenBlocksTheImport_data() {
    QTest::addColumn<bool>("routesOnly");
    QTest::newRow("singer") << false;
    QTest::newRow("conversion-routes") << true;
}

void ApplicationGuiTests::voiceContextChangeWhileTheDialogIsOpenBlocksTheImport() {
    QFETCH(bool, routesOnly);
    // A package resolution can change the clip's routes while the modal dialog
    // is open, so the import has to follow the live singer, not the snapshot.
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    auto languageContext = std::make_shared<FillLyric::LyricLanguageContext>(
        QStringList{QStringLiteral("cmn"), QStringLiteral("eng")}, QStringLiteral("cmn"),
        QStringLiteral("eng"));
    LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(), languageContext);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    QTRY_VERIFY2(canImport(dialog), "a routable choice must not block the import");
    QVERIFY(dialog.isVisible());

    QSignalSpy rejected(&dialog, &QuickFormDialog::rejected);
    QVERIFY(rejected.isValid());
    if (routesOnly) {
        auto singer = singingClip->singerInfo();
        const auto identifier = singer.identifier();
        QVERIFY(!singer.conversionLanguages().isEmpty());
        singer.setConversionLanguages({});
        singingClip->setOwnSingerAndSpeaker(singer, singingClip->speakerInfo());
        QVERIFY(singingClip->singerIdentifier() == identifier);
    } else {
        QList<LanguageInfo> languages;
        languages.emplace_back(QStringLiteral("cmn"), QStringLiteral("cmn"), QStringLiteral("g2p"));
        SingerInfo routed(
            {QStringLiteral("singer"), QStringLiteral("package"), QVersionNumber(1, 0)},
            QStringLiteral("Singer"), {}, languages, QStringLiteral("cmn"));
        routed.setResolutionState(ResolutionState::Resolved);
        routed.setConversionLanguages({QStringLiteral("cmn")});
        singingClip->setOwnSingerAndSpeaker(routed, {});
    }
    QTRY_VERIFY2(!dialog.isVisible(),
                 "the dialog must not commit a preview built for another singer or route");
    QVERIFY(!rejected.isEmpty());
    QCOMPARE(dialog.result(), int(QuickFormDialog::Rejected));
}
void ApplicationGuiTests::unroutableDetectedLanguageSurvivesTheConversion() {
    // No route can be loaded for this package, so the conversion fails. The
    // detected language still describes the lyric, so it must survive.
    FillLyric::G2pService g2p({QString(), QStringLiteral("missing-package"), QVersionNumber(1, 0)},
                              SynthrtEngine::instance().languageService());
    // Automatic mode with a route the detected language cannot use: the language
    // describes what the lyric is, so it survives the failed conversion.
    const FillLyric::LyricLanguageContext languageContext({QStringLiteral("cmn")},
                                                          QStringLiteral("cmn"), QString());
    LangNote note;
    note.lyric = QStringLiteral("abc");
    note.language = QStringLiteral("unknown");
    const auto results = g2p.convert({note}, languageContext);
    QCOMPARE(results.size(), 1);
    QCOMPARE(results.first().language, QStringLiteral("eng"));
    QCOMPARE(results.first().pronunciation, QStringLiteral("abc"));
}

void ApplicationGuiTests::fillLyricDerivesLanguageFromSlurFreeNotes() {
    // A slur keeps its own declaration but is not rewritten, so it must not vote
    // for the language Fill Lyrics starts on.
    createLyricSelection(0, true);
    if (QTest::currentTestFailed())
        return;
    QWindow owner;
    owner.resize(900, 500);
    owner.show();
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    const auto routes = LanguageCompatibility::supportedLanguages(singingClip->singerInfo());
    QVERIFY2(routes.size() >= 2, "The fixture singer needs two conversion routes");
    const auto primary = routes.first();
    const auto other = routes.at(1);
    const QList<Note *> notes(singingClip->notes().cbegin(), singingClip->notes().cend());
    QCOMPARE(notes.size(), 3);
    notes.at(0)->setLanguage(primary);
    notes.at(1)->setLanguage(other);
    QCOMPARE(notes.at(1)->lyric(), QStringLiteral("-"));
    appStatus->selectedNotes = QList<int>{notes.at(0)->id(), notes.at(1)->id()};
    const auto before = runtime.documentVersion();

    // Skipping the slur leaves the other note as the only voter.
    auto filtered = original;
    filtered.skipSlur = true;
    QVERIFY(runtime.settings().updateFillLyric({}, filtered));
    clipController->onFillLyric(&owner);
    QPointer<LyricDialog> dialog;
    QTRY_VERIFY(dialog = TestSupport::visibleDialogForWindow<LyricDialog>(owner));
    auto *base = dialog->findChild<FillLyric::LyricInputItem *>();
    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(base && language && base->languageIds().contains(primary));
    QCOMPARE(language->property("selectedLanguage").toString(), primary);
    dialog->reject();
    QTRY_VERIFY(!dialog || !dialog->isVisible());

    // Turning Skip Slur on inside the dialog drops the slur from the vote, so the
    // selector re-derives before the preview is rebuilt.
    auto unfiltered = original;
    unfiltered.skipSlur = false;
    QVERIFY(runtime.settings().updateFillLyric({}, unfiltered));
    clipController->onFillLyric(&owner);
    QTRY_VERIFY(dialog = TestSupport::visibleDialogForWindow<LyricDialog>(owner));
    base = dialog->findChild<FillLyric::LyricInputItem *>();
    language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    auto *skipSlur = LyricInput::item(base, QStringLiteral("lyricSkipSlur"));
    QVERIFY(language && skipSlur);
    QVERIFY2(language->property("selectedLanguage").toString().isEmpty(),
             "the saved skip state still lets the slur vote");
    LyricInput::click(base, skipSlur);
    QTRY_COMPARE(language->property("selectedLanguage").toString(), primary);
    dialog->reject();
    QCOMPARE(runtime.documentVersion(), before);
}

void ApplicationGuiTests::lyricLanguageContextKeepsTheDerivedChoiceImplicit() {
    using FillLyric::LyricLanguageContext;
    // The derived choice follows the notes being filled, so changing the skip
    // state refreshes it while a selection the user made does not move.
    LyricLanguageContext context({QStringLiteral("cmn"), QStringLiteral("yue")},
                                 QStringLiteral("cmn"), QString(),
                                 [](const bool skipSlur) {
                                     return skipSlur ? QStringLiteral("cmn") : QString();
                                 });
    QVERIFY(!context.choiceIsExplicit());
    QVERIFY(context.choice().isEmpty());
    QVERIFY(context.refreshChoice(true));
    QCOMPARE(context.choice(), QStringLiteral("cmn"));
    QVERIFY(!context.refreshChoice(true));
    QCOMPARE(context.choice(), QStringLiteral("cmn"));
    context.setChoice(QStringLiteral("yue"));
    QVERIFY(context.choiceIsExplicit());
    QVERIFY(!context.refreshChoice(false));
    QCOMPARE(context.choice(), QStringLiteral("yue"));
    // A canceled change restores the derived choice as derived.
    context.restoreChoice(QString(), false);
    QVERIFY(!context.choiceIsExplicit());
    QVERIFY(context.refreshChoice(true));
    QCOMPARE(context.choice(), QStringLiteral("cmn"));
    // Restoring an explicit choice keeps it explicit.
    context.setChoice(QStringLiteral("yue"));
    context.restoreChoice(QStringLiteral("yue"), true);
    QVERIFY(context.choiceIsExplicit());
    QVERIFY(!context.refreshChoice(false));
    QCOMPARE(context.choice(), QStringLiteral("yue"));
}

void ApplicationGuiTests::lyricLanguageSelectorOffersOnlySingerRoutes() {
    // The selector is the only source of the fill language, so it offers exactly
    // automatic detection plus the singer routes, and nothing can block the
    // import.
    auto languageContext = std::make_shared<FillLyric::LyricLanguageContext>(
        QStringList{QStringLiteral("cmn"), QStringLiteral("eng")}, QStringLiteral("cmn"),
        QStringLiteral("eng"));
    QCOMPARE(languageContext->selectableLanguages(),
             (QStringList{QStringLiteral("cmn"), QStringLiteral("eng")}));
    QCOMPARE(languageContext->priorityLanguages().first(), QStringLiteral("eng"));
    QCOMPARE(languageContext->resolvedNoteLanguage(QStringLiteral("unknown")),
             QStringLiteral("eng"));
    QCOMPARE(languageContext->resolvedNoteLanguage(QStringLiteral("cmn")), QStringLiteral("cmn"));

    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(), languageContext);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    QTRY_VERIFY2(canImport(dialog), "a routable choice must not block the import");

    auto *base = dialog.findChild<FillLyric::LyricInputItem *>();
    QVERIFY(base);
    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(language);
    QCOMPARE(language->property("count").toInt(), 3);
    QCOMPARE(base->languageIds().value(0), QString());
    QCOMPARE(language->property("selectedLanguage").toString(), QStringLiteral("eng"));
    LyricInput::choose(base, language, base->languageIds().indexOf(QStringLiteral("cmn")));
    QTRY_COMPARE(languageContext->choice(), QStringLiteral("cmn"));
    QTRY_VERIFY(canImport(dialog));
    QVERIFY(TestSupport::clickDialogButton(dialog, lyricCommand(false)));
}

void ApplicationGuiTests::changingTheLyricLanguageKeepsTheEditedPreview() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    auto settings = original;
    settings.baseVisible = true;
    settings.extensionVisible = true;
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    auto languageContext = std::make_shared<FillLyric::LyricLanguageContext>(
        QStringList{QStringLiteral("cmn"), QStringLiteral("eng")}, QStringLiteral("cmn"),
        QString());
    LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(), languageContext);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    splitIntoPreview(dialog, QStringLiteral("la"), FillLyric::Auto, true);
    if (QTest::currentTestFailed())
        return;
    auto *preview = dialog.findChild<FillLyric::LyricWrapView *>();
    QVERIFY(preview);
    auto *base = dialog.findChild<FillLyric::LyricInputItem *>();
    QVERIFY(base);
    auto *cellList = preview->cellLists().first();
    QVERIFY(!cellList->m_cells.isEmpty());
    auto *cell = cellList->m_cells.first();
    // Replacing the syllable is what the preview edit dialog does, and it marks
    // the note as revised.
    cellList->changeSyllable(cell, QStringLiteral("laa"));
    QVERIFY(cell->note()->revised);
    QCOMPARE(cell->note()->syllableRevised, QStringLiteral("laa"));

    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(language);
    const auto english = base->languageIds().indexOf(QStringLiteral("eng"));
    QVERIFY(english > 0);

    LyricInput::choose(base, language, english);
    answerPreviewQuestion(dialog, false);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(language->property("selectedLanguage").toString().isEmpty());
    QVERIFY(languageContext->choice().isEmpty());
    QCOMPARE(cell->note()->syllableRevised, QStringLiteral("laa"));
    QVERIFY(cell->note()->revised);

    LyricInput::choose(base, language, english);
    answerPreviewQuestion(dialog, true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(languageContext->choice(), QStringLiteral("eng"));
    QCOMPARE(preview->cellLists().size(), 1);
    QVERIFY(!preview->cellLists().first()->m_cells.first()->note()->revised);
    QVERIFY(TestSupport::clickDialogButton(dialog, lyricCommand(false)));
}
void ApplicationGuiTests::typedLyricsSurviveALanguageChange() {
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    auto settings = original;
    settings.baseVisible = true;
    settings.extensionVisible = true;
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    auto languageContext = std::make_shared<FillLyric::LyricLanguageContext>(
        QStringList{QStringLiteral("cmn"), QStringLiteral("eng")}, QStringLiteral("cmn"),
        QString());
    LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(), languageContext);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    splitIntoPreview(dialog, QStringLiteral("la"), FillLyric::Auto, true);
    if (QTest::currentTestFailed())
        return;
    auto *base = dialog.findChild<FillLyric::LyricInputItem *>();
    QVERIFY(base);
    base->setLyricText(QStringLiteral("la la newword"));
    QCOMPARE(base->lyricText(), QStringLiteral("la la newword"));

    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(language);
    const auto english = base->languageIds().indexOf(QStringLiteral("eng"));
    QVERIFY(english > 0);
    LyricInput::choose(base, language, english);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(languageContext->choice(), QStringLiteral("eng"));
    QVERIFY2(base->lyricText().contains(QStringLiteral("newword")),
             qPrintable(base->lyricText()));
    QVERIFY(TestSupport::clickDialogButton(dialog, lyricCommand(false)));
}
void ApplicationGuiTests::lyricRuleEditingChangesThePreviewAndPersists() {
    using TestSupport::lyricRuleControl;
    using TestSupport::lyricRuleRow;
    using TestSupport::clickLyricRuleControl;
    using TestSupport::selectLyricRuleTab;
    using TestSupport::typeLyricRuleText;
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    auto settings = original;
    settings.extensionVisible = false;
    settings.customSplitterRules.clear();
    settings.splitterOrder.clear();
    QVERIFY(runtime.settings().updateFillLyric({}, settings));
    const auto before = runtime.documentVersion();
    QString ruleId;
    QString baseline;
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    {
        LyricDialog dialog(singingClip, notes, singingClip->singerIdentifier(),
                           std::make_shared<FillLyric::LyricLanguageContext>(
                               QStringList{TestSupport::fixtureLanguage()},
                               TestSupport::fixtureLanguage(), QString()));
        dialog.show();
        dialog.requestActivate();
        QTRY_VERIFY(dialog.isActive());
        runRulePreview(dialog, baseline);
        if (QTest::currentTestFailed())
            return;
        selectLyricRuleTab(dialog.formItem(), LyricDialog::tr("Splitter"));
        if (QTest::currentTestFailed())
            return;
        const auto minimumSize = dialog.minimumSize();
        dialog.resize(minimumSize);
        QTRY_COMPARE(dialog.contentItem()->size(), QSizeF(minimumSize));
        QQuickItem *page = nullptr;
        QTRY_VERIFY((page = lyricRuleControl(dialog.formItem(), QStringLiteral("SplitterConfigTab"))) &&
                    page->isVisible());
        auto *add = lyricRuleControl(page, QStringLiteral("addLyricRule"));
        auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
        auto *list = lyricRuleControl(page, QStringLiteral("lyricRuleList"));
        QVERIFY(add && apply && list);
        clickLyricRuleControl(add);
        if (QTest::currentTestFailed())
            return;
        QQuickItem *name = nullptr;
        QQuickItem *pattern = nullptr;
        QTRY_VERIFY((name = lyricRuleControl(page, QStringLiteral("splitterRuleName"))) &&
                    name->isVisible() &&
                    (pattern = lyricRuleControl(page, QStringLiteral("splitterRulePatterns"))) &&
                    pattern->isVisible());
        {
            // The detail Loader can expose its fields before the new layout reaches the scene.
            QSignalSpy detailsSynced(&dialog, &QQuickWindow::afterSynchronizing);
            dialog.update();
            QTRY_VERIFY(!detailsSynced.isEmpty());
        }
        typeLyricRuleText(name, QStringLiteral("split-a"));
        typeLyricRuleText(pattern, QStringLiteral("(a"));
        if (QTest::currentTestFailed())
            return;
        bool sawWarning = false;
        TestSupport::ModalDialogResponse<QuickFormDialog> dismissWarning([&](QuickFormDialog &warning) {
            QCOMPARE(warning.transientParent(), &dialog);
            QCOMPARE(warning.title(), FillLyric::SplitterConfigTab::tr("Invalid Regex"));
            auto *text = lyricRuleControl(warning.formItem(), QStringLiteral("lyricRuleWarningText"));
            QVERIFY(text && text->property("text").toString().contains(QStringLiteral("(a")));
            clickLyricRuleControl(lyricRuleControl(warning.formItem(),
                                                    QStringLiteral("dismissLyricRuleWarning")));
            sawWarning = !QTest::currentTestFailed();
        }, [](const QuickFormDialog &warning) {
            return warning.objectName() == QStringLiteral("lyricRuleWarning");
        });
        clickLyricRuleControl(apply);
        QVERIFY(sawWarning);
        QVERIFY(appOptions->fillLyric()->customSplitterRules.isEmpty());
        typeLyricRuleText(pattern, QStringLiteral("(a)"));
        if (QTest::currentTestFailed())
            return;
        clickLyricRuleControl(apply);
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.size(), 1);
        ruleId = appOptions->fillLyric()->customSplitterRules.first().ruleId;
        QVERIFY(!ruleId.isEmpty());
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().name,
                 QStringLiteral("split-a"));
        QVERIFY(appOptions->fillLyric()->customSplitterRules.first().enabled);
        clickLyricRuleControl(lyricRuleControl(page, QStringLiteral("jumpToLyricRuleTest")));
        QString changed;
        runRulePreview(dialog, changed);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(changed != baseline);
        QVERIFY(changed.endsWith(QStringLiteral("l | a | l | a")));

        selectLyricRuleTab(dialog.formItem(), LyricDialog::tr("Splitter"));
        if (QTest::currentTestFailed())
            return;
        QQuickItem *row = nullptr;
        QTRY_VERIFY(row = lyricRuleRow(list, list->property("count").toInt() - 1));
        QCOMPARE(row->property("ruleName").toString(), QStringLiteral("split-a"));
        auto *enabled = lyricRuleControl(row, QStringLiteral("lyricRuleEnabled"));
        QVERIFY(enabled);
        clickLyricRuleControl(enabled);
        clickLyricRuleControl(apply);
        QVERIFY(!appOptions->fillLyric()->customSplitterRules.first().enabled);
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().ruleId, ruleId);
        QString disabled;
        runRulePreview(dialog, disabled);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(disabled, baseline);
        QVERIFY(TestSupport::clickDialogButton(dialog, LyricDialog::tr("&Cancel").remove(u'&')));
    }

    QFile file(appOptions->configPath());
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto saved = QJsonDocument::fromJson(file.readAll())
                           .object()
                           .value(QStringLiteral("fillLyric"))
                           .toObject()
                           .value(QStringLiteral("customSplitterRules"))
                           .toArray();
    QCOMPARE(saved.size(), 1);
    QCOMPARE(saved.first().toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("split-a"));
    QVERIFY(!saved.first().toObject().value(QStringLiteral("enabled")).toBool());
    QCOMPARE(saved.first().toObject().value(QStringLiteral("ruleId")).toString(), ruleId);
    file.close();
    LyricDialog reopened(singingClip, notes, singingClip->singerIdentifier(),
                         std::make_shared<FillLyric::LyricLanguageContext>(
                             QStringList{TestSupport::fixtureLanguage()},
                             TestSupport::fixtureLanguage(), QString()));
    reopened.show();
    reopened.requestActivate();
    selectLyricRuleTab(reopened.formItem(), LyricDialog::tr("Splitter"));
    if (QTest::currentTestFailed())
        return;
    auto *page = lyricRuleControl(reopened.formItem(), QStringLiteral("SplitterConfigTab"));
    auto *list = lyricRuleControl(page, QStringLiteral("lyricRuleList"));
    auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
    auto *remove = lyricRuleControl(page, QStringLiteral("removeLyricRule"));
    QVERIFY(page && list && apply && remove);
    QVERIFY(!remove->isEnabled());
    clickLyricRuleControl(apply);
    QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().ruleId, ruleId);
    list->forceActiveFocus();
    QTest::keyClick(&reopened, Qt::Key_End);
    const int last = list->property("count").toInt() - 1;
    QCOMPARE(list->property("currentIndex").toInt(), last);
    QQuickItem *savedRule = nullptr;
    QTRY_VERIFY(savedRule = lyricRuleRow(list, last));
    QCOMPARE(savedRule->property("ruleName").toString(), QStringLiteral("split-a"));
    auto *enabled = lyricRuleControl(savedRule, QStringLiteral("lyricRuleEnabled"));
    QVERIFY(enabled);
    QVERIFY(!enabled->property("checked").toBool());
    clickLyricRuleControl(enabled);
    clickLyricRuleControl(apply);
    QVERIFY(appOptions->fillLyric()->customSplitterRules.first().enabled);
    QString enabledPreview;
    runRulePreview(reopened, enabledPreview);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(enabledPreview != baseline);
    selectLyricRuleTab(reopened.formItem(), LyricDialog::tr("Splitter"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(remove->isEnabled());
    const auto builtins = appOptions->fillLyric()->builtinSplitterEnabled;
    clickLyricRuleControl(remove);
    QVERIFY(!remove->isEnabled());
    QCOMPARE(appOptions->fillLyric()->customSplitterRules.size(), 1);
    clickLyricRuleControl(apply);
    QVERIFY(appOptions->fillLyric()->customSplitterRules.isEmpty());
    QVERIFY(!appOptions->fillLyric()->splitterOrder.contains(QStringLiteral("split-a")));
    QCOMPARE(appOptions->fillLyric()->builtinSplitterEnabled, builtins);
    QString afterRemoval;
    runRulePreview(reopened, afterRemoval);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(afterRemoval, baseline);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(QJsonDocument::fromJson(file.readAll())
                .object()
                .value(QStringLiteral("fillLyric"))
                .toObject()
                .value(QStringLiteral("customSplitterRules"))
                .toArray()
                .isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
