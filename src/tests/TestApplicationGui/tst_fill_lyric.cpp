#include "tst_application_gui.h"
#include "../TestSupport/LyricRuleItems.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/WindowDialogs.h"
#include "../TestSupport/RenderedColors.h"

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
#include "Modules/FillLyric/Views/SplitterConfigTab.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "../TestSupport/QuickPianoCoordinates.h"

#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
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
#include <QScopeGuard>
#include <QSignalSpy>
#include <QWheelEvent>
#include <QWindow>
#include <QImage>
#include <QtTest/QTest>

#include <algorithm>

namespace {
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
            auto *base = dialog->formItem();
            QVERIFY(base);
            auto *input = LyricInput::item(base, QStringLiteral("lyricInput"));
            auto *importLrc = LyricInput::item(base, QStringLiteral("lyricImportLrc"));
            auto *foldPreview = LyricInput::item(base, QStringLiteral("lyricTogglePreview"));
            QVERIFY(input && importLrc && foldPreview);
            const auto originalText = input->property("text").toString();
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
                QTRY_COMPARE(input->property("text").toString(),
                             chooseFile ? TestSupport::fixtureLyric() + QStringLiteral("\n-")
                                        : originalText);
                QCOMPARE(runtime.documentVersion(), before);
                QVERIFY(!historyManager->canUndo());
            }
            const auto textBeforeZoom = input->property("text").toString();
            const auto fontSize = input->property("font").value<QFont>().pointSizeF();
            const auto position = input->mapToScene(input->boundingRect().center()).toPoint();
            const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
                QWheelEvent event(position, dialog->mapToGlobal(position), QPoint(), QPoint(0, delta),
                                  Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
                QApplication::sendEvent(dialog, &event);
            };
            wheel(240, Qt::ControlModifier);
            QCOMPARE(input->property("font").value<QFont>().pointSizeF(), fontSize + 2.0);
            const auto zoomed = runtime.settings().getSettings();
            QVERIFY(zoomed);
            QCOMPARE(zoomed.get().fillLyric.textEditFontSize, fontSize + 2.0);
            AppOptions reopened;
            QCOMPARE(reopened.fillLyric()->textEditFontSize, fontSize + 2.0);
            wheel(-120, Qt::NoModifier);
            QCOMPARE(input->property("font").value<QFont>().pointSizeF(), fontSize + 2.0);
            QCOMPARE(input->property("text").toString(), textBeforeZoom);
            QCOMPARE(runtime.documentVersion(), before);
            QVERIFY(!historyManager->canUndo());
            LyricInput::click(base, foldPreview);
            auto *preview = dialog->findChild<FillLyric::LyricWrapView *>();
            QVERIFY(preview && !preview->isVisible());
            const auto updated = runtime.settings().getSettings();
            QVERIFY(updated);
            QVERIFY(!updated.get().fillLyric.extensionVisible);
        } else {
            LyricInput::splitIntoPreview(*dialog, inputLyric, splitMode, preserveSlurs);
            if (QTest::currentTestFailed())
                return;
            if (verifyPreviewTheme) {
                auto *preview = dialog->findChild<FillLyric::LyricWrapView *>();
                QVERIFY(preview && preview->isVisible());
                auto *theme = ThemeManager::instance();
                const auto originalTheme = theme->currentThemeId();
                const auto originalVariant = theme->currentVariantId();
                const auto restoreTheme =
                    qScopeGuard([&] { QVERIFY(theme->applyTheme(originalTheme, originalVariant)); });
                QImage previousCell;
                for (const auto &variant : {QStringLiteral("light"), QStringLiteral("dark")}) {
                    QVERIFY(theme->applyTheme(QStringLiteral("lite"), variant));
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
                    const auto region = frame.copy(QRectF((blank - QPointF(3, 3)) * scale,
                                                           QSizeF(6, 6) * scale).toAlignedRect());
                    QVERIFY(TestSupport::countColor(region, background) >
                            region.width() * region.height() / 2);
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
        QVERIFY(TestSupport::clickDialogButton(*dialog, LyricInput::commandLabel(accept)));
    });
    clipController->onFillLyric(dialogOwner);
    QTRY_VERIFY(completed && !TestSupport::visibleDialogForWindow<LyricDialog>(*dialogOwner));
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
