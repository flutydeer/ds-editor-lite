#include "tst_application_gui.h"
#include "../TestSupport/LyricRuleItems.h"
#include "../TestSupport/VoicebankFixture.h"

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
#include "Modules/FillLyric/Widgets/RuleTestTab.h"
#include "Modules/FillLyric/Widgets/SplitterConfigTab.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollGraphicsView.h"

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
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QPointer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLineEdit>
#include <QPushButton>
#include <QMessageBox>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTabBar>
#include "UI/Views/Common/SegmentedTabBar.h"
#include <QTimer>
#include <QWheelEvent>
#include <QImage>
#include <QtTest/QTest>

#include <algorithm>

namespace {
    QPushButton *buttonWithText(QWidget *parent, const QString &text) {
        for (auto *button : parent->findChildren<QPushButton *>()) {
            if (button->text() == text)
                return button;
        }
        return nullptr;
    }

    template <typename Editor>
    void typeText(Editor *editor, const QString &text) {
        QVERIFY(editor);
        QTRY_VERIFY2(editor->isVisible(), qPrintable(editor->objectName()));
        QVERIFY2(editor->isEnabled(), qPrintable(editor->objectName()));
        QWidget *clickTarget = editor;
        if (auto *scrollArea = qobject_cast<QAbstractScrollArea *>(editor))
            clickTarget = scrollArea->viewport();
        QTest::mouseClick(clickTarget, Qt::LeftButton);
        QTRY_VERIFY(editor->hasFocus());
        QApplication::clipboard()->setText(text);
        QTest::keySequence(editor, QKeySequence::SelectAll);
        QTest::keySequence(editor, QKeySequence::Paste);
    }

    void splitIntoPreview(LyricDialog &dialog, const QString &lyric, const int splitMode,
                          const bool singleWord = false) {
        auto *base = dialog.findChild<FillLyric::LyricBaseWidget *>();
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
        bool confirmed = false;
        QTimer confirmPreview;
        confirmPreview.setSingleShot(true);
        QObject::connect(&confirmPreview, &QTimer::timeout, &dialog, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *question = qobject_cast<QMessageBox *>(modal);
            if (!question && modal)
                modal->reject();
            QVERIFY(question);
            const auto rejectOnFailure = qScopeGuard([&] {
                if (!confirmed)
                    question->reject();
            });
            auto *yes = question->button(QMessageBox::Yes);
            QVERIFY(yes);
            QTest::mouseClick(yes, Qt::LeftButton);
            confirmed = true;
        });
        confirmPreview.start(0);
        LyricInput::click(base, previewButton);
        confirmPreview.stop();
        QVERIFY(confirmed);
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
        const auto position = preview->mapContentToView(second->lyricRect().center()).toPoint();
        QVERIFY(preview->viewportRect().contains(position));
        QTest::mouseClick(preview, Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseDClick(preview, Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseRelease(preview, Qt::LeftButton, Qt::NoModifier, position);
        auto *editor = LyricInput::item(preview, QStringLiteral("lyricCellText"));
        QVERIFY(editor);
        QTRY_VERIFY(editor->hasActiveFocus());
        LyricInput::paste(preview, editor, QStringLiteral("-"));
        QTest::keyClick(preview, Qt::Key_Return);
        QCOMPARE(second->lyric(), QStringLiteral("-"));
        const auto output = dialog.exportLangNotes();
        QCOMPARE(output.langNotes.size(), 2);
        QCOMPARE(output.langNotes.at(1).lyric, QStringLiteral("-"));
    }

    void selectLyricTab(LyricDialog &dialog, const QString &title) {
        auto *tabs = dialog.findChild<SegmentedTabBar *>(QStringLiteral("lyricTabs"));
        QVERIFY(tabs);
        int selected = -1;
        for (int index = 0; index < tabs->count(); ++index) {
            if (tabs->tabText(index) == title)
                selected = index;
        }
        QVERIFY(selected >= 0);
        QTest::mouseClick(tabs, Qt::LeftButton, Qt::NoModifier, tabs->tabRect(selected).center());
        QCOMPARE(tabs->currentIndex(), selected);
        QCoreApplication::processEvents();
    }

    void runRulePreview(LyricDialog &dialog, QString &output) {
        selectLyricTab(dialog, LyricDialog::tr("Test"));
        if (QTest::currentTestFailed())
            return;
        auto *page = dialog.findChild<FillLyric::RuleTestTab *>();
        QVERIFY(page);
        auto *input = LyricInput::item(page, QStringLiteral("testInputEdit"));
        auto *result = LyricInput::item(page, QStringLiteral("testSplitOutput"));
        auto *run = LyricInput::item(page, QStringLiteral("runLyricRuleTest"));
        QVERIFY(result);
        QVERIFY(run);
        LyricInput::typeKeys(page, input, QStringLiteral("lala"));
        if (QTest::currentTestFailed())
            return;
        LyricInput::click(page, run);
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
    createPianoRoll();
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
    QTest::newRow("preview-cancel") << false << false << int(FillLyric::Auto) << false;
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
    bool interacted = false;
    QTimer operateDialog;
    operateDialog.setInterval(10);
    connect(&operateDialog, &QTimer::timeout, this, [&] {
        auto *dialog = qobject_cast<LyricDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        operateDialog.stop();
        const auto cancelOnFailure = qScopeGuard([&] {
            if (!interacted)
                dialog->reject();
        });
        for (const auto source : {Automation::InvocationSource::PublicJsonRpc,
                                  Automation::InvocationSource::PublicTaskContinuation}) {
            const auto replacement = runtime.documents().commitNewDocument(
                {.expected = before, .source = source},
                Automation::DocumentAutomationFacade::newDocumentDraft(false));
            QVERIFY(!replacement);
            QCOMPARE(replacement.getError().code, Automation::AutomationErrorCode::Busy);
        }
        if (fromLrc) {
            auto *base = dialog->findChild<FillLyric::LyricBaseWidget *>();
            QVERIFY(base);
            auto *input = LyricInput::item(base, QStringLiteral("lyricInput"));
            auto *importLrc = LyricInput::item(base, QStringLiteral("lyricImportLrc"));
            auto *foldPreview = LyricInput::item(base, QStringLiteral("lyricTogglePreview"));
            QVERIFY(input && importLrc && foldPreview);
            const auto originalText = base->lyricText();
            for (const bool chooseFile : {false, true}) {
                bool chosen = false;
                QTimer chooseLrc;
                chooseLrc.setInterval(10);
                connect(&chooseLrc, &QTimer::timeout, dialog, [&] {
                    QPointer<QFileDialog> picker =
                        qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                    if (!picker)
                        return;
                    chooseLrc.stop();
                    const auto closeOnFailure = qScopeGuard([&] {
                        if (picker && !chosen)
                            picker->reject();
                    });
                    if (chooseFile) {
                        auto *name = picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
                        auto *buttons = picker->findChild<QDialogButtonBox *>();
                        QVERIFY(name && buttons);
                        typeText(name, lrcPath);
                        if (QTest::currentTestFailed())
                            return;
                        auto *open = buttons->button(QDialogButtonBox::Open);
                        QVERIFY(open && open->isEnabled());
                        QTest::mouseClick(open, Qt::LeftButton);
                    } else {
                        QTest::keyClick(picker, Qt::Key_Escape);
                    }
                    chosen = true;
                });
                chooseLrc.start();
                LyricInput::click(base, importLrc);
                chooseLrc.stop();
                QVERIFY(chosen);
                QCOMPARE(base->lyricText(),
                         chooseFile ? TestSupport::fixtureLyric() + QStringLiteral("\n-")
                                    : originalText);
                QCOMPARE(runtime.documentVersion(), before);
                QVERIFY(!historyManager->canUndo());
            }
            const auto textBeforeZoom = base->lyricText();
            const auto fontSize = base->fontSize();
            const auto position = input->mapToScene(input->boundingRect().center()).toPoint();
            const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
                QWheelEvent event(position, base->mapToGlobal(position), QPoint(), QPoint(0, delta),
                                  Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
                QApplication::sendEvent(base, &event);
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
            auto *preview = dialog->findChild<FillLyric::LyricWrapView *>();
            QVERIFY(preview && preview->isVisible());
            const auto lines = preview->cellLists();
            QVERIFY(!lines.isEmpty() && !lines.first()->m_cells.isEmpty());
            QList<QList<FillLyric::LyricCell *>> cells;
            for (const auto *line : lines)
                cells.append(line->m_cells);
            auto *theme = ThemeManager::instance();
            const auto originalTheme = theme->currentThemeId();
            const auto restoreTheme =
                qScopeGuard([&] { QVERIFY(theme->applyTheme(originalTheme)); });
            QImage previousFrame;
            for (const auto &id : {QStringLiteral("lite-light"), QStringLiteral("lite-dark")}) {
                QVERIFY(theme->applyTheme(id));
                QTRY_COMPARE(preview->styleSheet(), theme->lyricStyleSheet());
                QCOMPARE(preview->cellLists(), lines);
                for (qsizetype index = 0; index < lines.size(); ++index)
                    QCOMPARE(lines.at(index)->m_cells, cells.at(index));
                const auto bounds = cells.first().first()->lyricRect();
                const auto cellRect =
                    QRectF(preview->mapContentToView(bounds.topLeft()), bounds.size())
                        .intersected(preview->viewportRect())
                        .toAlignedRect();
                QVERIFY(!cellRect.isEmpty());
                const auto background = theme->semanticColor(QStringLiteral("surface.input"));
                const auto getCell = [&] {
                    const auto image = preview->grabFramebuffer();
                    if (image.isNull() || !preview->width())
                        return QImage{};
                    const qreal scale = qreal(image.width()) / preview->width();
                    const auto blank = (preview->viewportRect().bottomRight() - QPointF(12, 10)) * scale;
                    if (image.pixelColor(blank.toPoint()).rgb() != background.rgb())
                        return QImage{};
                    return image.copy(QRectF(cellRect.x() * scale, cellRect.y() * scale,
                                             cellRect.width() * scale, cellRect.height() * scale).toAlignedRect());
                };
                QImage current;
                QTRY_VERIFY(!(current = getCell()).isNull());
                if (!previousFrame.isNull())
                    QVERIFY(current != previousFrame);
                previousFrame = current;
                QCOMPARE(runtime.documentVersion(), before);
                QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDialog);
                QVERIFY(!historyManager->canUndo());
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
        auto *button = buttonWithText(dialog, LyricDialog::tr(accept ? "&Import" : "&Cancel"));
        QVERIFY(button);
        QTest::mouseClick(button, Qt::LeftButton);
        interacted = true;
    });
    operateDialog.start();
    clipController->onFillLyric(view.get());
    operateDialog.stop();
    QVERIFY(interacted);
    if (QTest::currentTestFailed())
        return;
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
        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        QVERIFY(historyManager->canUndo());
        historyManager->undo();
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBeforeDialog);
        QVERIFY(!historyManager->canUndo());
        historyManager->redo();
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), committed);
        QCOMPARE(singingClip->findNoteById(selected.first())->lyric(), firstLyric);
        QCOMPARE(singingClip->findNoteById(selected.at(1))->lyric(), QStringLiteral("-"));
    } else {
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    dialog.setLangNotes();
    if (QTest::currentTestFailed())
        return;
    const auto exported = dialog.exportLangNotes().langNotes;
    QVERIFY(!exported.isEmpty());
    QCOMPARE(exported.first().language, QStringLiteral("eng"));
    QCOMPARE(exported.first().syllableRevised, QStringLiteral("laa"));
    QTest::mouseClick(buttonWithText(&dialog, LyricDialog::tr("&Cancel")), Qt::LeftButton);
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    splitIntoPreview(dialog, TestSupport::fixtureLyric(), FillLyric::Auto);
    if (QTest::currentTestFailed())
        return;
    auto *base = dialog.findChild<FillLyric::LyricBaseWidget *>();
    auto *input = LyricInput::item(base, QStringLiteral("lyricInput"));
    QVERIFY(base && input);
    const auto typedLyrics = QStringLiteral("la la unsaved");
    LyricInput::paste(base, input, typedLyrics);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(base->lyricText(), typedLyrics);
    const auto contextBefore = singingClip->effectiveVoiceContext();
    QSignalSpy voiceChanges(singingClip, &SingingClip::voiceContextChanged);
    QSignalSpy rejected(&dialog, &QDialog::rejected);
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
    auto *import = buttonWithText(&dialog, LyricDialog::tr("&Import"));
    QVERIFY(import && import->isEnabled());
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
    QTest::mouseClick(buttonWithText(&dialog, LyricDialog::tr("&Cancel")), Qt::LeftButton);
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    auto *import = buttonWithText(&dialog, LyricDialog::tr("&Import"));
    QVERIFY(import);
    QVERIFY2(import->isEnabled(), "a routable choice must not block the import");
    QVERIFY(dialog.isVisible());

    QSignalSpy rejected(&dialog, &QDialog::rejected);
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
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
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

    bool settingsApplied = false;
    bool interacted = false;
    const auto initialChoice = [&](const bool skipSlur) {
        auto settings = original;
        settings.skipSlur = skipSlur;
        settingsApplied = static_cast<bool>(runtime.settings().updateFillLyric({}, settings));
        QString choice;
        interacted = false;
        QTimer operateDialog;
        operateDialog.setInterval(10);
        connect(&operateDialog, &QTimer::timeout, this, [&] {
            auto *dialog = qobject_cast<LyricDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            operateDialog.stop();
            auto *base = dialog->findChild<FillLyric::LyricBaseWidget *>();
            if (auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"))) {
                interacted = base->languageIds().contains(primary);
                choice = language->property("selectedLanguage").toString();
            }
            dialog->reject();
        });
        operateDialog.start();
        clipController->onFillLyric(view.get());
        operateDialog.stop();
        return choice;
    };

    // Skipping the slur leaves the other note as the only voter.
    QCOMPARE(initialChoice(true), primary);
    QVERIFY(interacted);
    QVERIFY(settingsApplied);
    // Without the skip the two declarations tie, so detection takes over.
    QVERIFY(initialChoice(false).isEmpty());
    QVERIFY(interacted);
    QVERIFY(settingsApplied);

    // Turning Skip Slur on inside the dialog drops the slur from the vote, so the
    // selector re-derives before the preview is rebuilt.
    bool toggled = false;
    QString beforeToggle;
    QString afterToggle;
    QTimer operateToggle;
    operateToggle.setInterval(10);
    connect(&operateToggle, &QTimer::timeout, this, [&] {
        auto *dialog = qobject_cast<LyricDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        operateToggle.stop();
        auto *base = dialog->findChild<FillLyric::LyricBaseWidget *>();
        auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
        auto *skipSlur = LyricInput::item(base, QStringLiteral("lyricSkipSlur"));
        if (language && skipSlur) {
            beforeToggle = language->property("selectedLanguage").toString();
            LyricInput::click(base, skipSlur);
            // Rebuilding the preview can ask for confirmation first.
            if (QApplication::activeModalWidget() != dialog) {
                if (auto *child = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                    child->reject();
            }
            afterToggle = language->property("selectedLanguage").toString();
            toggled = true;
        }
        dialog->reject();
    });
    operateToggle.start();
    clipController->onFillLyric(view.get());
    operateToggle.stop();
    QVERIFY(toggled);
    QVERIFY2(beforeToggle.isEmpty(), "the saved skip state still lets the slur vote");
    QCOMPARE(afterToggle, primary);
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    auto *import = buttonWithText(&dialog, LyricDialog::tr("&Import"));
    QVERIFY(import);
    QVERIFY2(import->isEnabled(), "a routable choice must not block the import");

    auto *base = dialog.findChild<FillLyric::LyricBaseWidget *>();
    QVERIFY(base);
    auto *language = LyricInput::item(base, QStringLiteral("lyricLanguage"));
    QVERIFY(language);
    QCOMPARE(language->property("count").toInt(), 3);
    QCOMPARE(base->languageIds().value(0), QString());
    QCOMPARE(language->property("selectedLanguage").toString(), QStringLiteral("eng"));
    LyricInput::choose(base, language, base->languageIds().indexOf(QStringLiteral("cmn")));
    QCOMPARE(languageContext->choice(), QStringLiteral("cmn"));
    QVERIFY(import->isEnabled());
    QTest::mouseClick(buttonWithText(&dialog, LyricDialog::tr("&Cancel")), Qt::LeftButton);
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    splitIntoPreview(dialog, QStringLiteral("la"), FillLyric::Auto, true);
    if (QTest::currentTestFailed())
        return;
    auto *preview = dialog.findChild<FillLyric::LyricWrapView *>();
    QVERIFY(preview);
    auto *base = dialog.findChild<FillLyric::LyricBaseWidget *>();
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

    bool declined = false;
    QTimer decline;
    decline.setSingleShot(true);
    QObject::connect(&decline, &QTimer::timeout, &dialog, [&] {
        auto *question = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        QVERIFY(question);
        auto *no = question->button(QMessageBox::No);
        QVERIFY(no);
        QTest::mouseClick(no, Qt::LeftButton);
        declined = true;
    });
    decline.start(0);
    LyricInput::choose(base, language, english);
    decline.stop();
    QVERIFY2(declined, "changing the language over an edited preview must ask first");
    QVERIFY2(language->property("selectedLanguage").toString().isEmpty(),
             qPrintable(language->property("selectedLanguage").toString()));
    QVERIFY(languageContext->choice().isEmpty());
    QCOMPARE(cell->note()->syllableRevised, QStringLiteral("laa"));
    QVERIFY(cell->note()->revised);

    bool confirmed = false;
    QTimer confirm;
    confirm.setSingleShot(true);
    QObject::connect(&confirm, &QTimer::timeout, &dialog, [&] {
        auto *question = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        QVERIFY(question);
        auto *yes = question->button(QMessageBox::Yes);
        QVERIFY(yes);
        QTest::mouseClick(yes, Qt::LeftButton);
        confirmed = true;
    });
    confirm.start(0);
    LyricInput::choose(base, language, english);
    confirm.stop();
    QVERIFY(confirmed);
    QCOMPARE(languageContext->choice(), QStringLiteral("eng"));
    QCOMPARE(preview->cellLists().size(), 1);
    QVERIFY(!preview->cellLists().first()->m_cells.first()->note()->revised);
    QTest::mouseClick(buttonWithText(&dialog, LyricDialog::tr("&Cancel")), Qt::LeftButton);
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    splitIntoPreview(dialog, QStringLiteral("la"), FillLyric::Auto, true);
    if (QTest::currentTestFailed())
        return;
    auto *base = dialog.findChild<FillLyric::LyricBaseWidget *>();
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
    QTest::mouseClick(buttonWithText(&dialog, LyricDialog::tr("&Cancel")), Qt::LeftButton);
}
void ApplicationGuiTests::lyricRuleEditingChangesThePreviewAndPersists() {
    using TestSupport::lyricRuleControl;
    using TestSupport::lyricRuleRow;
    createLyricSelection();
    if (QTest::currentTestFailed())
        return;
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().fillLyric;
    const auto restore = qScopeGuard([&] { runtime.settings().updateFillLyric({}, original); });
    auto settings = original;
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
        dialog.activateWindow();
        QTRY_VERIFY(dialog.isVisible());
        QTRY_VERIFY(dialog.isActiveWindow());
        selectLyricTab(dialog, LyricDialog::tr("Test"));
        if (QTest::currentTestFailed())
            return;
        dialog.resize(dialog.minimumSize());
        runRulePreview(dialog, baseline);
        if (QTest::currentTestFailed())
            return;
        selectLyricTab(dialog, LyricDialog::tr("Splitter"));
        if (QTest::currentTestFailed())
            return;
        auto *page = dialog.findChild<FillLyric::SplitterConfigTab *>();
        QVERIFY(page);
        auto *add = lyricRuleControl(page, QStringLiteral("addLyricRule"));
        auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
        auto *list = lyricRuleControl(page, QStringLiteral("lyricRuleList"));
        QVERIFY(add && apply && list);
        LyricInput::click(page, add);
        auto *name = lyricRuleControl(page, QStringLiteral("splitterRuleName"));
        auto *pattern = lyricRuleControl(page, QStringLiteral("splitterRulePatterns"));
        QVERIFY(name && pattern);
        LyricInput::typeKeys(page, name, QStringLiteral("split-a"));
        LyricInput::typeKeys(page, pattern, QStringLiteral("(a"));
        if (QTest::currentTestFailed())
            return;
        bool sawWarning = false;
        QTimer dismissWarning;
        dismissWarning.setSingleShot(true);
        connect(&dismissWarning, &QTimer::timeout, &dialog, [&] {
            auto *warning = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            const auto fallback = qScopeGuard([&] {
                if (warning && !sawWarning)
                    warning->reject();
            });
            QVERIFY(warning);
            QCOMPARE(warning->windowTitle(), FillLyric::SplitterConfigTab::tr("Invalid Regex"));
            auto *view = warning->findChild<QQuickWidget *>();
            QVERIFY(view);
            auto *text = lyricRuleControl(view, QStringLiteral("lyricRuleWarningText"));
            QVERIFY(text && text->property("text").toString().contains(QStringLiteral("(a")));
            LyricInput::click(view, lyricRuleControl(view, QStringLiteral("dismissLyricRuleWarning")));
            sawWarning = !QTest::currentTestFailed();
        });
        dismissWarning.start(0);
        LyricInput::click(page, apply);
        dismissWarning.stop();
        QVERIFY(sawWarning);
        QVERIFY(appOptions->fillLyric()->customSplitterRules.isEmpty());
        LyricInput::typeKeys(page, pattern, QStringLiteral("(a)"));
        if (QTest::currentTestFailed())
            return;
        LyricInput::click(page, apply);
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.size(), 1);
        ruleId = appOptions->fillLyric()->customSplitterRules.first().ruleId;
        QVERIFY(!ruleId.isEmpty());
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().name,
                 QStringLiteral("split-a"));
        QVERIFY(appOptions->fillLyric()->customSplitterRules.first().enabled);
        LyricInput::click(page, lyricRuleControl(page, QStringLiteral("jumpToLyricRuleTest")));
        QString changed;
        runRulePreview(dialog, changed);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(changed != baseline);
        QVERIFY(changed.endsWith(QStringLiteral("l | a | l | a")));

        selectLyricTab(dialog, LyricDialog::tr("Splitter"));
        if (QTest::currentTestFailed())
            return;
        QQuickItem *row = nullptr;
        QTRY_VERIFY(row = lyricRuleRow(list, list->property("count").toInt() - 1));
        QCOMPARE(row->property("ruleName").toString(), QStringLiteral("split-a"));
        auto *enabled = lyricRuleControl(row, QStringLiteral("lyricRuleEnabled"));
        QVERIFY(enabled);
        LyricInput::click(page, enabled);
        LyricInput::click(page, apply);
        QVERIFY(!appOptions->fillLyric()->customSplitterRules.first().enabled);
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().ruleId, ruleId);
        QString disabled;
        runRulePreview(dialog, disabled);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(disabled, baseline);
        auto *cancel = buttonWithText(&dialog, LyricDialog::tr("&Cancel"));
        QVERIFY(cancel);
        QTest::mouseClick(cancel, Qt::LeftButton);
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
    reopened.activateWindow();
    selectLyricTab(reopened, LyricDialog::tr("Splitter"));
    if (QTest::currentTestFailed())
        return;
    auto *page = reopened.findChild<FillLyric::SplitterConfigTab *>();
    auto *list = lyricRuleControl(page, QStringLiteral("lyricRuleList"));
    auto *apply = lyricRuleControl(page, QStringLiteral("applyLyricRules"));
    auto *remove = lyricRuleControl(page, QStringLiteral("removeLyricRule"));
    QVERIFY(page && list && apply && remove);
    QVERIFY(!remove->isEnabled());
    LyricInput::click(page, apply);
    QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().ruleId, ruleId);
    page->setFocus();
    list->forceActiveFocus();
    QTest::keyClick(page, Qt::Key_End);
    const int last = list->property("count").toInt() - 1;
    QTRY_COMPARE(list->property("currentIndex").toInt(), last);
    QQuickItem *savedRule = nullptr;
    QTRY_VERIFY(savedRule = lyricRuleRow(list, last));
    QCOMPARE(savedRule->property("ruleName").toString(), QStringLiteral("split-a"));
    auto *enabled = lyricRuleControl(savedRule, QStringLiteral("lyricRuleEnabled"));
    QVERIFY(enabled);
    QVERIFY(!enabled->property("checked").toBool());
    LyricInput::click(page, enabled);
    LyricInput::click(page, apply);
    QVERIFY(appOptions->fillLyric()->customSplitterRules.first().enabled);
    QString enabledPreview;
    runRulePreview(reopened, enabledPreview);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(enabledPreview != baseline);
    selectLyricTab(reopened, LyricDialog::tr("Splitter"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(remove->isEnabled());
    const auto builtins = appOptions->fillLyric()->builtinSplitterEnabled;
    LyricInput::click(page, remove);
    QVERIFY(!remove->isEnabled());
    QCOMPARE(appOptions->fillLyric()->customSplitterRules.size(), 1);
    LyricInput::click(page, apply);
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
