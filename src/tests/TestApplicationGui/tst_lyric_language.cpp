#include "tst_application_gui.h"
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
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "Utils/LanguageDisplayUtils.h"

#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QClipboard>
#include <QPointer>
#include <QKeySequence>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QWindow>
#include <QtTest/QTest>

#include <algorithm>

namespace {
    int languageIndex(const QQuickItem &choice, const QString &language) {
        return choice.property("model").toStringList().indexOf(LanguageDisplayUtils::displayName(language));
    }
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
    QVERIFY(TestSupport::clickDialogButton(dialog, LyricInput::commandLabel(false)));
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
    LyricInput::splitIntoPreview(dialog, TestSupport::fixtureLyric(), FillLyric::Auto);
    if (QTest::currentTestFailed())
        return;
    auto *base = dialog.formItem();
    auto *input = LyricInput::item(base, QStringLiteral("lyricInput"));
    QVERIFY(base && input);
    const auto typedLyrics = QStringLiteral("la la unsaved");
    LyricInput::paste(base, input, typedLyrics);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(input->property("text").toString(), typedLyrics);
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
    QCOMPARE(input->property("text").toString(), typedLyrics);
    auto *preview = dialog.findChild<FillLyric::LyricWrapView *>();
    QVERIFY(preview && preview->isVisible());
    const auto output = dialog.exportLangNotes();
    QCOMPARE(output.langNotes.size(), 2);
    QCOMPARE(output.langNotes.first().lyric, TestSupport::fixtureLyric());
    QCOMPARE(output.langNotes.at(1).lyric, QStringLiteral("-"));
    QTRY_VERIFY(LyricInput::canImport(dialog));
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
    QVERIFY(TestSupport::clickDialogButton(dialog, LyricInput::commandLabel(false)));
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
    QTRY_VERIFY2(LyricInput::canImport(dialog), "a routable choice must not block the import");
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
    auto *base = dialog->formItem();
    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(base && language);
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
    base = dialog->formItem();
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
    QTRY_VERIFY2(LyricInput::canImport(dialog), "a routable choice must not block the import");

    auto *base = dialog.formItem();
    QVERIFY(base);
    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(language);
    QCOMPARE(language->property("count").toInt(), 3);
    QCOMPARE(language->property("model").toStringList().value(0),
             QCoreApplication::translate("LyricInputItem", "Auto Detect"));
    QCOMPARE(language->property("selectedLanguage").toString(), QStringLiteral("eng"));
    LyricInput::choose(base, language, languageIndex(*language, QStringLiteral("cmn")));
    QTRY_COMPARE(languageContext->choice(), QStringLiteral("cmn"));
    QTRY_VERIFY(LyricInput::canImport(dialog));
    QVERIFY(TestSupport::clickDialogButton(dialog, LyricInput::commandLabel(false)));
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
    LyricInput::splitIntoPreview(dialog, QStringLiteral("la"), FillLyric::Auto, true);
    if (QTest::currentTestFailed())
        return;
    auto *preview = dialog.findChild<FillLyric::LyricWrapView *>();
    QVERIFY(preview);
    auto *base = dialog.formItem();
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
    const auto english = languageIndex(*language, QStringLiteral("eng"));
    QVERIFY(english > 0);

    LyricInput::choose(base, language, english);
    LyricInput::answerPreviewQuestion(dialog, false);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(language->property("selectedLanguage").toString().isEmpty());
    QVERIFY(languageContext->choice().isEmpty());
    QCOMPARE(cell->note()->syllableRevised, QStringLiteral("laa"));
    QVERIFY(cell->note()->revised);

    LyricInput::choose(base, language, english);
    LyricInput::answerPreviewQuestion(dialog, true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(languageContext->choice(), QStringLiteral("eng"));
    QCOMPARE(preview->cellLists().size(), 1);
    QVERIFY(!preview->cellLists().first()->m_cells.first()->note()->revised);
    QVERIFY(TestSupport::clickDialogButton(dialog, LyricInput::commandLabel(false)));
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
    LyricInput::splitIntoPreview(dialog, QStringLiteral("la"), FillLyric::Auto, true);
    if (QTest::currentTestFailed())
        return;
    auto *base = dialog.formItem();
    QVERIFY(base);
    auto *input = LyricInput::item(base, QStringLiteral("lyricInput"));
    QVERIFY(input);
    LyricInput::paste(base, input, QStringLiteral("la la newword"));
    if (QTest::currentTestFailed())
        return;

    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(language);
    const auto english = languageIndex(*language, QStringLiteral("eng"));
    QVERIFY(english > 0);
    LyricInput::choose(base, language, english);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(languageContext->choice(), QStringLiteral("eng"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("la la newword"));
    QVERIFY(TestSupport::clickDialogButton(dialog, LyricInput::commandLabel(false)));
}
