#include "tst_application_gui.h"
#include "../TestSupport/VoicebankFixture.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/FillLyric/Controls/CellList.h"
#include "Modules/FillLyric/Controls/EditDialog.h"
#include "Modules/FillLyric/Controls/LyricCell.h"
#include "Modules/FillLyric/Controls/PhonicTextEdit.h"
#include "Modules/FillLyric/LangCommon.h"
#include "Modules/FillLyric/LyricTab.h"
#include "Modules/FillLyric/Utils/G2pService.h"
#include "Modules/FillLyric/Widgets/RuleListItemWidget.h"
#include "Modules/FillLyric/Widgets/RuleListWidget.h"
#include "Modules/FillLyric/Widgets/RuleTestTab.h"
#include "Modules/FillLyric/Widgets/SplitterConfigTab.h"
#include "Modules/FillLyric/Widgets/SplitterDetailPanel.h"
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
#include <QCheckBox>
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
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTabBar>
#include <QTabWidget>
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
        auto *text = base->findChild<FillLyric::PhonicTextEdit *>();
        auto *previewButton = buttonWithText(base, QStringLiteral(">>"));
        auto *mode = base->findChild<QComboBox *>();
        auto *splitters = base->findChild<QLineEdit *>();
        QVERIFY(previewButton && mode && splitters);
        QTRY_VERIFY(mode->isVisible());
        mode->setFocus();
        QTRY_VERIFY(mode->hasFocus());
        QTest::keyClick(mode, Qt::Key_Home);
        for (int index = 0; index < splitMode; ++index)
            QTest::keyClick(mode, Qt::Key_Down);
        QCOMPARE(mode->currentIndex(), splitMode);
        QCOMPARE(splitters->isVisible(), splitMode == FillLyric::Custom);
        if (splitMode == FillLyric::Custom) {
            typeText(splitters, QStringLiteral(";"));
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
        typeText(text, input);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(text->toPlainText(), input);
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
        QTest::mouseClick(previewButton, Qt::LeftButton);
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
            const auto *preview = cells.first()->note();
            QVERIFY(preview->g2pId.isEmpty());
            QVERIFY(preview->language != QStringLiteral("unknown"));
            if (TestSupport::usingBundledVoicebank()) {
                // The bundled fixture's cmn route accepts a pinyin syllable as-is, so the
                // converted value is the expected constant rather than a value that differs
                // from the input text.
                QCOMPARE(cells.first()->syllable(), QStringLiteral("la"));
                QVERIFY2(preview->candidates.contains(cells.first()->syllable()),
                         "Preview must preserve the language and pronunciation candidates");
            } else {
                // The containment above is satisfied by the fallback value as well, so it cannot
                // tell a converted preview from one that echoed the input. With an external
                // fixture voicebank the conversion does run, so the preview must carry a
                // pronunciation that differs from the lyric it replaced.
                QVERIFY(!preview->candidates.isEmpty());
                QVERIFY2(preview->candidates.first() != lyric,
                         "the preview must carry the converted pronunciation, not the input lyric");
            }
        }
        if (singleWord) {
            const auto output = dialog.exportLangNotes();
            QCOMPARE(output.langNotes.size(), 1);
            QCOMPARE(output.langNotes.first().lyric, lyric);
            return;
        }

        bool edited = false;
        auto *second = cells.at(1);
        const auto position = preview->mapFromScene(second->lyricRect().center());
        QVERIFY(preview->viewport()->rect().contains(position));
        QTimer editPreview;
        editPreview.setSingleShot(true);
        QObject::connect(&editPreview, &QTimer::timeout, &dialog, [&] {
            auto *modal = qobject_cast<QDialog *>(QApplication::activePopupWidget());
            if (!modal)
                modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto *popup = dynamic_cast<FillLyric::EditDialog *>(modal);
            if (!popup && modal)
                modal->reject();
            QVERIFY(popup);
            const auto rejectOnFailure = qScopeGuard([&] {
                if (!edited)
                    popup->reject();
            });
            auto *editor = popup->findChild<QLineEdit *>();
            typeText(editor, QStringLiteral("-"));
            if (QTest::currentTestFailed())
                return;
            QTest::keyClick(editor, Qt::Key_Return);
            edited = true;
        });
        QTest::mouseClick(preview->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        editPreview.start(0);
        QTest::mouseDClick(preview->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseRelease(preview->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        editPreview.stop();
        QVERIFY(edited);
        // The cell editor is a Qt::Popup. The offscreen platform has no window manager
        // that reactivates the dialog after the popup closes, so a later click inside it
        // cannot take focus.
        dialog.activateWindow();
        QTRY_VERIFY(dialog.isActiveWindow());
        QCOMPARE(second->lyric(), QStringLiteral("-"));
        const auto output = dialog.exportLangNotes();
        QCOMPARE(output.langNotes.size(), 2);
        QCOMPARE(output.langNotes.at(1).lyric, QStringLiteral("-"));
    }

    void selectLyricTab(LyricDialog &dialog, const QString &title) {
        auto *tabs = dialog.findChild<QTabWidget *>();
        QVERIFY(tabs);
        int selected = -1;
        for (int index = 0; index < tabs->count(); ++index) {
            if (tabs->tabText(index) == title)
                selected = index;
        }
        QVERIFY(selected >= 0);
        QTest::mouseClick(tabs->tabBar(), Qt::LeftButton, Qt::NoModifier,
                          tabs->tabBar()->tabRect(selected).center());
        QCOMPARE(tabs->currentIndex(), selected);
        QCoreApplication::processEvents();
    }

    void runRulePreview(LyricDialog &dialog, QString &output) {
        selectLyricTab(dialog, LyricDialog::tr("Test"));
        if (QTest::currentTestFailed())
            return;
        auto *page = dialog.findChild<FillLyric::RuleTestTab *>();
        QVERIFY(page);
        auto *input = page->findChild<QPlainTextEdit *>("testInputEdit");
        auto *result = page->findChild<QPlainTextEdit *>("testOutputEdit");
        auto *run = buttonWithText(page, FillLyric::RuleTestTab::tr("Run Test"));
        QVERIFY(result);
        QVERIFY(run);
        typeText(input, QStringLiteral("lala"));
        if (QTest::currentTestFailed())
            return;
        QTest::mouseClick(run, Qt::LeftButton);
        QVERIFY(result->isReadOnly());
        output = result->toPlainText();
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
    const auto inputLyric = !fromLrc && TestSupport::usingBundledVoicebank()
                               ? QStringLiteral("啦") : TestSupport::fixtureLyric();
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
            auto *input = base->findChild<FillLyric::PhonicTextEdit *>();
            auto *importLrc =
                buttonWithText(base, QCoreApplication::translate("LyricBaseWidget", "Import Lrc"));
            auto *foldPreview = buttonWithText(base, FillLyric::LyricTab::tr("Fold Preview"));
            QVERIFY(input && importLrc && foldPreview);
            const auto originalText = input->toPlainText();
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
                QTest::mouseClick(importLrc, Qt::LeftButton);
                chooseLrc.stop();
                QVERIFY(chosen);
                QCOMPARE(input->toPlainText(),
                         chooseFile ? TestSupport::fixtureLyric() + QStringLiteral("\n-")
                                    : originalText);
                QCOMPARE(runtime.documentVersion(), before);
                QVERIFY(!historyManager->canUndo());
            }
            const auto textBeforeZoom = input->toPlainText();
            const auto fontSize = input->font().pointSizeF();
            const auto position = input->viewport()->rect().center();
            const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
                QWheelEvent event(position, input->viewport()->mapToGlobal(position), QPoint(),
                                  QPoint(0, delta), Qt::NoButton, modifiers, Qt::NoScrollPhase,
                                  false);
                QApplication::sendEvent(input->viewport(), &event);
            };
            wheel(240, Qt::ControlModifier);
            QCOMPARE(input->font().pointSizeF(), fontSize + 2.0);
            const auto zoomed = runtime.settings().getSettings();
            QVERIFY(zoomed);
            QCOMPARE(zoomed.get().fillLyric.textEditFontSize, fontSize + 2.0);
            AppOptions reopened;
            QCOMPARE(reopened.fillLyric()->textEditFontSize, fontSize + 2.0);
            wheel(-120, Qt::NoModifier);
            QCOMPARE(input->font().pointSizeF(), fontSize + 2.0);
            QCOMPARE(input->toPlainText(), textBeforeZoom);
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
            QTest::mouseClick(foldPreview, Qt::LeftButton);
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
                const auto cellRect = preview->mapFromScene(cells.first().first()->lyricRect())
                                          .boundingRect()
                                          .intersected(preview->viewport()->rect());
                QVERIFY(!cellRect.isEmpty());
                const auto frame = preview->viewport()->grab(cellRect).toImage();
                QVERIFY(!frame.isNull());
                if (!previousFrame.isNull())
                    QVERIFY(frame != previousFrame);
                previousFrame = frame;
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
    if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
        QSKIP("Typing into the lyric dialog requires a real window system");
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
    auto *input = base ? base->findChild<FillLyric::PhonicTextEdit *>() : nullptr;
    QVERIFY(base && input);
    const auto typedLyrics = QStringLiteral("la la unsaved");
    typeText(input, typedLyrics);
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
    FillLyric::G2pService g2p({QString(), QStringLiteral("missing-package"), QVersionNumber(1, 0)});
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
            const auto combos = base ? base->findChildren<QComboBox *>() : QList<QComboBox *>{};
            for (const auto *combo : combos) {
                if (combo->findData(primary) < 0)
                    continue;
                choice = combo->currentData().toString();
                interacted = true;
                break;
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
        QComboBox *language = nullptr;
        const auto combos = base ? base->findChildren<QComboBox *>() : QList<QComboBox *>{};
        for (auto *combo : combos) {
            if (combo->findData(primary) >= 0)
                language = combo;
        }
        const auto checks = base ? base->findChildren<QCheckBox *>() : QList<QCheckBox *>{};
        auto *skipSlur = checks.isEmpty() ? nullptr : checks.first();
        if (language && skipSlur) {
            beforeToggle = language->currentData().toString();
            skipSlur->setChecked(true);
            // Rebuilding the preview can ask for confirmation first.
            if (QApplication::activeModalWidget() != dialog) {
                if (auto *child = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                    child->reject();
            }
            afterToggle = language->currentData().toString();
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
    QComboBox *language = nullptr;
    for (auto *combo : base->findChildren<QComboBox *>()) {
        if (combo->findData(QStringLiteral("cmn")) >= 0)
            language = combo;
    }
    QVERIFY(language);
    QCOMPARE(language->count(), 3);
    QCOMPARE(language->itemData(0).toString(), QString());
    QCOMPARE(language->currentData().toString(), QStringLiteral("eng"));
    language->setCurrentIndex(language->findData(QStringLiteral("cmn")));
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
    QMetaObject::invokeMethod(cellList, "changeSyllable", Qt::DirectConnection,
                              Q_ARG(FillLyric::LyricCell *, cell),
                              Q_ARG(QString, QStringLiteral("laa")));
    QVERIFY(cell->note()->revised);
    QCOMPARE(cell->note()->syllableRevised, QStringLiteral("laa"));

    QComboBox *language = nullptr;
    for (auto *combo : base->findChildren<QComboBox *>()) {
        if (combo->findData(QStringLiteral("cmn")) >= 0)
            language = combo;
    }
    QVERIFY(language);
    const auto english = language->findData(QStringLiteral("eng"));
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
    language->setCurrentIndex(english);
    decline.stop();
    QVERIFY2(declined, "changing the language over an edited preview must ask first");
    QVERIFY2(language->currentData().toString().isEmpty(),
             qPrintable(language->currentData().toString()));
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
    language->setCurrentIndex(english);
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

    QComboBox *language = nullptr;
    for (auto *combo : base->findChildren<QComboBox *>()) {
        if (combo->findData(QStringLiteral("cmn")) >= 0)
            language = combo;
    }
    QVERIFY(language);
    const auto english = language->findData(QStringLiteral("eng"));
    QVERIFY(english > 0);
    language->setCurrentIndex(english);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(languageContext->choice(), QStringLiteral("eng"));
    QVERIFY2(base->lyricText().contains(QStringLiteral("newword")),
             qPrintable(base->lyricText()));
    QTest::mouseClick(buttonWithText(&dialog, LyricDialog::tr("&Cancel")), Qt::LeftButton);
}
void ApplicationGuiTests::lyricRuleEditingChangesThePreviewAndPersists() {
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
        runRulePreview(dialog, baseline);
        if (QTest::currentTestFailed())
            return;
        selectLyricTab(dialog, LyricDialog::tr("Splitter"));
        if (QTest::currentTestFailed())
            return;
        auto *page = dialog.findChild<FillLyric::SplitterConfigTab *>();
        QVERIFY(page);
        auto *add = buttonWithText(page, QStringLiteral("+"));
        auto *apply = buttonWithText(page, FillLyric::SplitterConfigTab::tr("Apply"));
        QVERIFY(add);
        QVERIFY(apply);
        QTest::mouseClick(add, Qt::LeftButton);
        auto *details = page->findChild<FillLyric::SplitterDetailPanel *>();
        QVERIFY(details);
        auto *name = details->findChild<QLineEdit *>();
        QPlainTextEdit *pattern = nullptr;
        for (auto *editor : details->findChildren<QPlainTextEdit *>()) {
            if (!editor->isReadOnly())
                pattern = editor;
        }
        typeText(name, QStringLiteral("split-a"));
        typeText(pattern, QStringLiteral("(a)"));
        if (QTest::currentTestFailed())
            return;
        QTest::mouseClick(apply, Qt::LeftButton);
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.size(), 1);
        ruleId = appOptions->fillLyric()->customSplitterRules.first().ruleId;
        QVERIFY(!ruleId.isEmpty());
        QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().name,
                 QStringLiteral("split-a"));
        QVERIFY(appOptions->fillLyric()->customSplitterRules.first().enabled);
        QString changed;
        runRulePreview(dialog, changed);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(changed != baseline);
        QVERIFY(changed.endsWith(QStringLiteral("l | a | l | a")));

        selectLyricTab(dialog, LyricDialog::tr("Splitter"));
        if (QTest::currentTestFailed())
            return;
        auto *list = page->findChild<FillLyric::RuleListWidget *>();
        QVERIFY(list);
        auto *item = list->item(list->count() - 1);
        list->scrollToItem(item);
        auto *row = qobject_cast<FillLyric::RuleListItemWidget *>(list->itemWidget(item));
        QVERIFY(row);
        QVERIFY(!row->isBuiltin());
        auto *enabled = row->findChild<QCheckBox *>();
        QVERIFY(enabled);
        QTest::mouseClick(enabled, Qt::LeftButton);
        QTest::mouseClick(apply, Qt::LeftButton);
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
    FillLyric::RuleListItemWidget *savedRule = nullptr;
    for (auto *row : reopened.findChildren<FillLyric::RuleListItemWidget *>()) {
        if (row->name() == QStringLiteral("split-a"))
            savedRule = row;
    }
    QVERIFY(savedRule);
    QVERIFY(!savedRule->isRuleEnabled());
    auto *apply = buttonWithText(reopened.findChild<FillLyric::SplitterConfigTab *>(),
                                 FillLyric::SplitterConfigTab::tr("Apply"));
    QVERIFY(apply);
    QTest::mouseClick(apply, Qt::LeftButton);
    QCOMPARE(appOptions->fillLyric()->customSplitterRules.first().ruleId, ruleId);
    auto *enabled = savedRule->findChild<QCheckBox *>();
    QVERIFY(enabled);
    QTest::mouseClick(enabled, Qt::LeftButton);
    QTest::mouseClick(apply, Qt::LeftButton);
    QVERIFY(appOptions->fillLyric()->customSplitterRules.first().enabled);
    QString enabledPreview;
    runRulePreview(reopened, enabledPreview);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(enabledPreview != baseline);
    selectLyricTab(reopened, LyricDialog::tr("Splitter"));
    if (QTest::currentTestFailed())
        return;
    auto *page = reopened.findChild<FillLyric::SplitterConfigTab *>();
    auto *list = page->findChild<FillLyric::RuleListWidget *>();
    auto *remove = buttonWithText(page, QStringLiteral("-"));
    QVERIFY(list && remove);
    auto *customItem = list->item(list->count() - 1);
    list->scrollToItem(customItem);
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                      list->visualItemRect(customItem).center());
    QVERIFY(remove->isEnabled());
    const auto builtins = appOptions->fillLyric()->builtinSplitterEnabled;
    QTest::mouseClick(remove, Qt::LeftButton);
    QVERIFY(!remove->isEnabled());
    QCOMPARE(appOptions->fillLyric()->customSplitterRules.size(), 1);
    QTest::mouseClick(apply, Qt::LeftButton);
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
