#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Modules/Audio/AudioSettings.h"
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Dialogs/Audio/AudioExportProgressDialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Support/ObjectContext.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDate>
#include <QFileInfo>
#include <QFile>
#include <QFontMetricsF>
#include <QKeySequence>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTimer>
#include <QQuickWindow>
#include <QtTest/QTest>

#include <sndfile.h>

#include <array>
#include <utility>

namespace {
    using Audio::AudioExporter;
    using Audio::AudioExporterConfig;

    QQuickItem *exportItem(QuickFormDialog &dialog, const QString &name) {
        return TestSupport::findQuickItem(dialog.formItem(), [&](QQuickItem *item) {
            return item->objectName() == name;
        });
    }

    QQuickItem *exportButton(QQuickWindow &dialog, const QString &text) {
        return TestSupport::findQuickItem(dialog.contentItem(), [&](QQuickItem *item) {
            return item->isVisible() && item->property("commandId").isValid() &&
                   item->property("text").toString() == text;
        });
    }

    void clickControl(QQuickItem *item, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QVERIFY(item);
        auto *window = item->window();
        QVERIFY(window);
        QTest::mouseClick(window, Qt::LeftButton, modifiers, TestSupport::quickCenter(item), 0);
    }

    struct ExportControls {
        explicit ExportControls(AudioExportDialog &dialog)
            : fileName(exportItem(dialog, "audioExportFileName")),
              directory(exportItem(dialog, "audioExportDirectory")),
              suffix(exportItem(dialog, "audioExportFileNameSuffix")),
              preview(exportItem(dialog, "audioExportFileNamePreview")),
              fileType(exportItem(dialog, "audioExportFileType")),
              sampleRate(exportItem(dialog, "audioExportSampleRate")),
              formatOption(exportItem(dialog, "audioExportFormatOption")),
              compression(exportItem(dialog, "audioExportCompression")),
              mixing(exportItem(dialog, "audioExportMixing")),
              source(exportItem(dialog, "audioExportSource")),
              tracks(exportItem(dialog, "audioExportTracks")),
              preset(exportItem(dialog, "audioExportPreset")),
              warningCard(exportItem(dialog, "audioExportWarningCard")),
              warningText(exportItem(dialog, "audioExportWarningText")),
              cancel(exportButton(dialog, AudioExportDialog::tr("Cancel"))),
              exporter(dialog.findChild<AudioExporter *>()) {
        }

        // Controls both modes share.
        bool valid() const {
            return fileName && suffix && directory && preview && fileType && sampleRate &&
                   formatOption && mixing && warningCard && warningText && cancel && exporter;
        }

        // Controls only the advanced mode offers.
        bool advanced() const {
            return source && tracks && preset && compression;
        }

        QQuickItem *fileName;
        QQuickItem *directory;
        QQuickItem *suffix;
        QQuickItem *preview;
        QQuickItem *fileType;
        QQuickItem *sampleRate;
        QQuickItem *formatOption;
        QQuickItem *compression;
        QQuickItem *mixing;
        QQuickItem *source;
        QQuickItem *tracks;
        QQuickItem *preset;
        QQuickItem *warningCard;
        QQuickItem *warningText;
        QQuickItem *cancel;
        AudioExporter *exporter;
    };

    // The dialog starts from the recorded configuration, so each case has to
    // reset it to make the defaults predictable.
    void resetExportPreferences() {
        AudioSettings::setAudioExporterLastConfig({});
    }

    void pasteText(QQuickItem *edit, const QString &text) {
        QVERIFY(edit);
        auto *window = edit->window();
        QVERIFY(window);
        edit->forceActiveFocus();
        QApplication::clipboard()->setText(text);
        QTest::keySequence(window, QKeySequence::SelectAll);
        QTest::keySequence(window, QKeySequence::Paste);
    }

    QQuickItem *choiceEditor(QQuickItem *choice) {
        return choice->property("editor").value<QQuickItem *>();
    }

    bool chooseOption(QQuickItem *combo, int index) {
        auto *window = combo ? combo->window() : nullptr;
        if (!window)
            return false;
        combo->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Home);
        for (int i = 0; i < index && combo->property("currentIndex").toInt() != index; ++i)
            QTest::keyClick(window, Qt::Key_Down);
        return combo->property("currentIndex").toInt() == index;
    }

    void inspectExportPlan(AudioExportDialog &dialog, const QStringList &expectedFiles,
                           AudioExporter::Warning expectedWarnings) {
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        QVERIFY(runtime);
        const auto document = runtime->documentVersion().documentId;
        clickControl(exportButton(dialog, AudioExportDialog::tr("Dry &Run")));
        QPointer<QuickFormDialog> preview =
            TestSupport::visibleDialogForWindow<QuickFormDialog>(dialog);
        QVERIFY(preview);
        QCOMPARE(preview->title(), AudioExportDialog::tr("Dry Run"));
        QCOMPARE(preview->modality(), Qt::WindowModal);
        QVERIFY(runtime->documentBusy(document));
        QVERIFY(QTest::qWaitForWindowExposed(preview.data()));
        auto *files = exportItem(*preview, "audioExportPlanFiles");
        auto *warnings = exportItem(*preview, "audioExportPlanWarnings");
        QVERIFY(files);
        QCOMPARE(files->property("count").toInt(), expectedFiles.size());
        for (int i = 0; i < expectedFiles.size(); ++i) {
            QQuickItem *entry = nullptr;
            QTRY_VERIFY((entry =
                exportItem(*preview, QStringLiteral("audioExportPlanFile-%1").arg(i))));
            QCOMPARE(QDir::fromNativeSeparators(entry->property("text").toString()),
                     expectedFiles.at(i));
            if (expectedWarnings &
                (AudioExporter::W_WillOverwrite | AudioExporter::W_DuplicatedFile)) {
                auto *icon = entry->findChild<QQuickItem *>("audioExportPlanWarningIcon");
                QVERIFY(icon && icon->isVisible());
                QVERIFY(!entry->property("warning").toString().isEmpty());
            }
        }
        const auto messages = AudioExporter::warningText(expectedWarnings);
        if (!messages.isEmpty()) {
            QVERIFY(warnings && warnings->isVisible());
            QCOMPARE(warnings->property("count").toInt(), messages.size());
            for (int i = 0; i < messages.size(); ++i) {
                QQuickItem *entry = nullptr;
                QTRY_VERIFY((entry =
                    exportItem(*preview, QStringLiteral("audioExportPlanWarning-%1").arg(i))));
                QCOMPARE(entry->property("text").toString(), messages.at(i));
            }
        }
        if (expectedWarnings)
            QVERIFY(TestSupport::clickDialogButton(*preview, AudioExportDialog::tr("OK")));
        else
            QTest::keyClick(preview.data(), Qt::Key_Return);
        QTRY_VERIFY(!preview || !preview->isVisible());
        QVERIFY(!runtime->documentBusy(document));
    }
}

QString ApplicationGuiTests::createWaveFixture(const QString &path) const {
    SF_INFO info{};
    info.samplerate = 8000;
    info.channels = 1;
    info.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
#ifdef Q_OS_WIN
    auto *file = sf_wchar_open(reinterpret_cast<const wchar_t *>(path.utf16()), SFM_WRITE, &info);
#else
    auto *file = sf_open(QFile::encodeName(path).constData(), SFM_WRITE, &info);
#endif
    if (!file)
        return QString::fromUtf8(sf_strerror(nullptr));
    std::array<float, 800> samples{};
    for (size_t i = 0; i < samples.size(); ++i)
        samples[i] = i % 16 < 8 ? 0.25f : -0.25f;
    const auto written = sf_writef_float(file, samples.data(), samples.size());
    const auto closed = sf_close(file);
    if (written != sf_count_t(samples.size()) || closed != 0)
        return QStringLiteral("Cannot write the complete audio fixture: %1").arg(path);
    return {};
}

void ApplicationGuiTests::createExportTracks() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    for (const auto &name : {QStringLiteral("Lead"), QStringLiteral("Harmony")}) {
        Automation::TrackDraftDto draft;
        draft.name = name;
        QVERIFY(runtime.project().insertTrack(commandContext(),
                                              context->m_appModel->tracks().size(), draft));
    }
    historyManager->reset();
}

void ApplicationGuiTests::exportFormatUpdatesFileNamePreview() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    QTemporaryDir output;
    QVERIFY(output.isValid());
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    AudioExportDialog dialog(AudioExportDialog::Variant::Advanced);
    ExportControls controls(dialog);
    QVERIFY(controls.valid());
    QSignalSpy started(&dialog, &AudioExportDialog::exportStarted);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isVisible());

    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    pasteText(controls.directory, output.path());
    pasteText(controls.fileName, QStringLiteral("mix_${sampleRate}.wav"));
    auto *channel = exportItem(dialog, "audioExportChannel");
    QVERIFY(channel);
    QVERIFY(chooseOption(channel, 0));
    QVERIFY(controls.exporter->config().formatMono());
    QVERIFY(chooseOption(channel, 1));
    QVERIFY(!controls.exporter->config().formatMono());
    QVERIFY(choiceEditor(controls.sampleRate));
    pasteText(choiceEditor(controls.sampleRate), QStringLiteral("48000"));
    QCOMPARE(controls.exporter->config().formatSampleRate(), 48000.0);
    QCOMPARE(QFileInfo(controls.preview->property("text").toString()).fileName(),
             QStringLiteral("mix_48000.wav"));
    QCOMPARE(
        QDir::cleanPath(QFileInfo(controls.preview->property("text").toString()).absolutePath()),
        QDir::cleanPath(output.path()));

    for (const auto &[format, extension] : std::array{
             std::pair{AudioExporterConfig::FT_Flac,      QStringLiteral("flac")},
             std::pair{AudioExporterConfig::FT_OggVorbis, QStringLiteral("ogg") },
             std::pair{AudioExporterConfig::FT_Mp3,       QStringLiteral("mp3") },
             std::pair{AudioExporterConfig::FT_Wav,       QStringLiteral("wav") }
    }) {
        QVERIFY(chooseOption(controls.fileType, format));
        QCOMPARE(controls.fileName->property("text").toString(),
                 QStringLiteral("mix_${sampleRate}"));
        QCOMPARE(controls.suffix->property("text").toString(),
                 QStringLiteral(".%1").arg(extension));
        QCOMPARE(controls.exporter->config().fileType(), format);
        QCOMPARE(QFileInfo(controls.preview->property("text").toString()).fileName(),
                 QStringLiteral("mix_48000.%1").arg(extension));
        const bool lossy =
            format == AudioExporterConfig::FT_OggVorbis || format == AudioExporterConfig::FT_Mp3;
        QCOMPARE(bool(controls.exporter->warning() & AudioExporter::W_LossyFormat), lossy);
        if (lossy) {
            inspectExportPlan(dialog,
                              {output.filePath(QStringLiteral("mix_48000.%1").arg(extension))},
                              AudioExporter::W_LossyFormat);
            if (QTest::currentTestFailed())
                return;
        }
    }

    const auto longDirectory = output.filePath(QString(144, QLatin1Char('x')));
    const auto longPath = QDir(longDirectory).filePath(QStringLiteral("mix_48000.wav"));
    pasteText(controls.directory, longDirectory);
    QCOMPARE(controls.exporter->dryRun(), QStringList{longPath});
    auto *previewSelection = exportItem(dialog, "audioExportFileNamePreviewSelection");
    QVERIFY(previewSelection && previewSelection->property("contentWidth").toReal() >
                                    previewSelection->width());
    previewSelection->forceActiveFocus(Qt::TabFocusReason);
    QVERIFY(previewSelection->hasActiveFocus());
    QTest::keySequence(&dialog, QKeySequence::SelectAll);
    QTest::keySequence(&dialog, QKeySequence::Copy);
    QCOMPARE(QApplication::clipboard()->text(), longPath);
    inspectExportPlan(dialog, {longPath}, {});
    if (QTest::currentTestFailed())
        return;
    auto *browse = exportItem(dialog, "audioExportBrowse");
    QVERIFY(browse);
    QTemporaryDir browserRoot;
    QVERIFY(browserRoot.isValid());
    const QDir startFolder(QFileInfo(browserRoot.path()).canonicalFilePath());
    const auto chosenName = QStringLiteral("target folder");
    QVERIFY(startFolder.mkdir(QStringLiteral("another folder")));
    QVERIFY(startFolder.mkdir(chosenName));
    const QDir chosenFolder(startFolder.filePath(chosenName));
    const auto chooseDirectory = [&](bool cancel) {
        clickControl(browse);
        QPointer<QQuickWindow> picker;
        QTRY_VERIFY((picker = qobject_cast<QQuickWindow *>(QGuiApplication::modalWindow())) &&
                    picker.data() != &dialog);
        const auto close = qScopeGuard([&] {
            if (picker && picker->isVisible())
                picker->close();
        });
        QCOMPARE(picker->transientParent(), &dialog);
        QCOMPARE(picker->modality(), Qt::WindowModal);
        QVERIFY(QTest::qWaitForWindowExposed(picker.data()));
        auto *folders = TestSupport::findQuickItem(picker->contentItem(), [](QQuickItem *item) {
            return item->objectName() == QStringLiteral("folderDialogListView");
        });
        QVERIFY(folders);
        auto *model = folders->property("model").value<QObject *>();
        QVERIFY(model);
        QTRY_COMPARE(QFileInfo(model->property("folder").toUrl().toLocalFile()).canonicalFilePath(),
                     startFolder.path());
        if (cancel) {
            QTest::keyClick(picker.data(), Qt::Key_Escape);
        } else {
            QQuickItem *target = nullptr;
            QTRY_VERIFY((target = TestSupport::findQuickItem(folders, [&](QQuickItem *item) {
                return item->property("fileName").toString() == chosenName;
            })));
            clickControl(target);
            QTRY_COMPARE(folders->property("currentItem").value<QQuickItem *>(), target);
            const auto label = QCoreApplication::translate("QPlatformTheme", "Open");
            QQuickItem *open = nullptr;
            QTRY_VERIFY((open = TestSupport::findQuickItem(picker->contentItem(), [&](QQuickItem *item) {
                return item->isVisible() && item->isEnabled() &&
                       item->metaObject()->indexOfSignal("clicked()") >= 0 &&
                       item->property("text").toString() == label;
            })));
            clickControl(open);
        }
        QTRY_VERIFY(!picker || !picker->isVisible());
        QTRY_COMPARE(QGuiApplication::focusWindow(), &dialog);
    };
    pasteText(controls.directory, startFolder.path());
    const auto beforeBrowse = controls.exporter->config();
    chooseDirectory(true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(controls.exporter->config(), beforeBrowse);
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Flac));
    for (const auto mixing : {AudioExporterConfig::MO_Mixed, AudioExporterConfig::MO_Separated}) {
        QVERIFY(chooseOption(controls.mixing, mixing));
        pasteText(controls.directory, startFolder.path());
        chooseDirectory(false);
        if (QTest::currentTestFailed())
            return;
        pasteText(controls.fileName, QStringLiteral("chosen"));
        QCOMPARE(controls.fileType->property("currentIndex").toInt(),
                 int(AudioExporterConfig::FT_Flac));
        QTRY_COMPARE(QDir::cleanPath(controls.directory->property("text").toString()),
                     chosenFolder.path());
        const auto expectedFiles =
            mixing == AudioExporterConfig::MO_Mixed
                ? QStringList{chosenFolder.filePath(QStringLiteral("chosen.flac"))}
                : QStringList{chosenFolder.filePath(QStringLiteral("chosen_1_Lead.flac")),
                              chosenFolder.filePath(QStringLiteral("chosen_2_Harmony.flac"))};
        QCOMPARE(controls.exporter->dryRun(), expectedFiles);
    }

    QCOMPARE(started.count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    const auto afterSettings = runtime.settings().getSettings();
    QVERIFY(afterSettings && afterSettings.get().audio == settings.get().audio);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(QDir(output.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
    QVERIFY(chosenFolder.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
}

void ApplicationGuiTests::exportSourcesAndMixingUpdateFilePlan() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    QTemporaryDir output;
    QVERIFY(output.isValid());
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    AudioExportDialog dialog(AudioExportDialog::Variant::Advanced);
    ExportControls controls(dialog);
    QVERIFY(controls.valid());
    QSignalSpy started(&dialog, &AudioExportDialog::exportStarted);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isVisible());

    pasteText(controls.directory, output.path());
    pasteText(controls.fileName, QStringLiteral("stems.wav"));
    QVERIFY(chooseOption(controls.source, AudioExporterConfig::SO_All));
    QVERIFY(!controls.tracks->isEnabled());
    QCOMPARE(controls.tracks->property("count").toInt(), 2);
    auto *lead = exportItem(dialog, "audioExportTrack-0");
    auto *harmony = exportItem(dialog, "audioExportTrack-1");
    QVERIFY(lead && harmony);
    QCOMPARE(lead->property("modelData").toString(), QStringLiteral("Lead"));
    QCOMPARE(harmony->property("modelData").toString(), QStringLiteral("Harmony"));
    QVERIFY(chooseOption(controls.mixing, AudioExporterConfig::MO_Separated));
    QCOMPARE(controls.fileName->property("text").toString(), QStringLiteral("stems"));
    QCOMPARE(controls.suffix->property("text").toString(), QStringLiteral(".wav"));
    QCOMPARE(controls.exporter->dryRun(), QStringList({output.filePath("stems_1_Lead.wav"),
                                                       output.filePath("stems_2_Harmony.wav")}));

    QVERIFY(chooseOption(controls.source, AudioExporterConfig::SO_Custom));
    QVERIFY(controls.tracks->isEnabled());
    QVERIFY(controls.tracks->contains(
        harmony->mapToItem(controls.tracks, harmony->boundingRect().center())));
    clickControl(harmony);
    QVERIFY(!lead->property("selected").toBool());
    QVERIFY(harmony->property("selected").toBool());
    QCOMPARE(controls.exporter->config().source(), QList<int>{1});
    QCOMPARE(controls.exporter->dryRun(), QStringList{output.filePath("stems_2_Harmony.wav")});
    QCOMPARE(QDir::cleanPath(controls.preview->property("text").toString()),
             QDir::cleanPath(output.filePath("stems_2_Harmony.wav")));

    QVERIFY(chooseOption(controls.mixing, AudioExporterConfig::MO_Mixed));
    QCOMPARE(controls.fileName->property("text").toString(), QStringLiteral("stems"));
    QCOMPARE(controls.exporter->config().source(), QList<int>{1});
    QCOMPARE(controls.exporter->dryRun(), QStringList{output.filePath("stems.wav")});

    pasteText(controls.fileName, QStringLiteral("${trackName}.wav"));
    const QStringList invalidMixedTemplate{output.filePath(QStringLiteral("${trackName}.wav"))};
    QCOMPARE(controls.exporter->dryRun(), invalidMixedTemplate);
    QVERIFY(controls.exporter->warning() & AudioExporter::W_UnrecognizedTemplate);
    inspectExportPlan(dialog, invalidMixedTemplate, AudioExporter::W_UnrecognizedTemplate);
    if (QTest::currentTestFailed())
        return;
    pasteText(controls.fileName, QStringLiteral("stems.wav"));

    QVERIFY(chooseOption(controls.mixing, AudioExporterConfig::MO_Separated));
    clickControl(harmony, Qt::ControlModifier);
    QVERIFY(controls.exporter->config().source().isEmpty());
    QVERIFY(controls.exporter->dryRun().isEmpty());
    QVERIFY(controls.preview->property("text").toString().isEmpty());
    QVERIFY(controls.exporter->warning() & AudioExporter::W_NoFile);
    inspectExportPlan(dialog, {}, AudioExporter::W_NoFile);
    if (QTest::currentTestFailed())
        return;

    QVERIFY(chooseOption(controls.source, AudioExporterConfig::SO_All));
    pasteText(controls.fileName, QStringLiteral("stems.wav"));
    // Two tracks that share a name resolve to the same file, which the exporter
    // reports as a duplicated file.
    const auto first = context->m_appModel->tracks().at(0);
    const auto second = context->m_appModel->tracks().at(1);
    const auto secondName = second->name();
    second->setName(first->name());
    pasteText(controls.fileName, QStringLiteral("stems_${trackName}.wav"));
    const QStringList collisions{output.filePath("stems_Lead.wav"),
                                 output.filePath("stems_Lead.wav")};
    QCOMPARE(controls.exporter->dryRun(), collisions);
    QVERIFY(controls.exporter->warning() & AudioExporter::W_DuplicatedFile);
    inspectExportPlan(dialog, collisions, AudioExporter::W_DuplicatedFile);
    second->setName(secondName);
    if (QTest::currentTestFailed())
        return;

    pasteText(controls.fileName, QStringLiteral("${today}_${$}_${unknown}_${trackName}.wav"));
    const auto prefix = QDate::currentDate().toString("yyyyMMdd") + "_$_${unknown}_";
    const QStringList unrecognized{output.filePath(prefix + "Lead.wav"),
                                   output.filePath(prefix + "Harmony.wav")};
    QCOMPARE(controls.exporter->dryRun(), unrecognized);
    QVERIFY(controls.exporter->warning() & AudioExporter::W_UnrecognizedTemplate);
    inspectExportPlan(dialog, unrecognized, AudioExporter::W_UnrecognizedTemplate);
    if (QTest::currentTestFailed())
        return;

    pasteText(controls.fileName, QStringLiteral("stems_${trackIndex}_${trackName}.wav"));
    QVERIFY(!controls.exporter->warning());
    QCOMPARE(controls.exporter->dryRun(), QStringList({output.filePath("stems_1_Lead.wav"),
                                                       output.filePath("stems_2_Harmony.wav")}));
    clickControl(exportButton(dialog, AudioExportDialog::tr("Dry &Run")));
    QPointer<QuickFormDialog> preview =
        TestSupport::visibleDialogForWindow<QuickFormDialog>(dialog);
    QVERIFY(preview && runtime.documentBusy(before.documentId));
    dialog.reject();
    QVERIFY(!preview || !preview->isVisible());
    QVERIFY(!runtime.documentBusy(before.documentId));
    QCOMPARE(started.count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(QDir(output.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
}

void ApplicationGuiTests::exportPresetDialogsSaveOverwriteAndDeleteTheSelectedPreset() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto restore =
        qScopeGuard([&] { QVERIFY(runtime.settings().updateAudio({}, settings.get().audio)); });
    const auto before = runtime.documentVersion();
    AudioExportDialog dialog(AudioExportDialog::Variant::Advanced);
    ExportControls controls(dialog);
    QVERIFY(controls.valid());
    QVERIFY(controls.advanced());
    auto *save = exportItem(dialog, "audioExportSavePreset");
    auto *remove = exportItem(dialog, "audioExportDeletePreset");
    auto *presets = controls.preset;
    QVERIFY(save && remove && presets);
    QSignalSpy started(&dialog, &AudioExportDialog::exportStarted);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    const QString name = QStringLiteral("Export preset from the dialog");
    QVERIFY(!AudioExporter::presets().contains(name));
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    pasteText(controls.fileName, QStringLiteral("initial.wav"));
    const auto activePrompt = [&](bool naming) -> QQuickWindow * {
        auto *prompt = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
        return prompt && prompt == QGuiApplication::modalWindow() && prompt->isExposed() &&
                       prompt->transientParent() == &dialog &&
                       prompt->objectName() == QStringLiteral("dialogPrompt") &&
                       prompt->property("naming").toBool() == naming ? prompt : nullptr;
    };
    const auto enterName = [&](bool accept, bool checkTheme = false) {
        QPointer<QQuickWindow> prompt;
        QTRY_VERIFY((prompt = activePrompt(true)) && prompt->activeFocusItem() &&
                    prompt->activeFocusItem()->objectName() == QStringLiteral("dialogPresetName"));
        QVERIFY(runtime.documentBusy(before.documentId));
        if (checkTheme) {
            auto *theme = ThemeManager::instance();
            const auto previousTheme = theme->currentThemeId();
            const auto restoreTheme = qScopeGuard([&] { theme->applyThemePreference(previousTheme); });
            const auto previousColor = prompt->color();
            const auto alternateTheme = previousTheme == ThemeIds::defaultThemeId()
                                            ? ThemeIds::lightThemeId()
                                            : ThemeIds::defaultThemeId();
            QVERIFY(theme->applyTheme(alternateTheme));
            QCOMPARE(prompt->color(), dialog.color());
            QVERIFY(prompt->color() != previousColor);
            QVERIFY(prompt->isVisible());
        }
        if (accept) {
            auto *field = prompt->activeFocusItem();
            QVERIFY(field);
            QApplication::clipboard()->setText(name);
            QTest::keySequence(prompt, QKeySequence::SelectAll);
            QTest::keySequence(prompt, QKeySequence::Paste);
            QCOMPARE(field->property("text").toString(), name);
            QTest::keyClick(prompt, Qt::Key_Return);
        } else {
            QTest::keyClick(prompt, Qt::Key_Escape);
        }
        QVERIFY(!prompt || !prompt->isVisible());
    };
    const auto saveAs = [&](bool overwrite) {
        const bool existing = AudioExporter::presets().contains(name);
        clickControl(save);
        enterName(true);
        if (QTest::currentTestFailed())
            return;
        if (existing) {
            QPointer<QQuickWindow> prompt;
            QTRY_VERIFY((prompt = activePrompt(false)));
            QVERIFY(runtime.documentBusy(before.documentId));
            auto *choice = prompt->findChild<QQuickItem *>(
                overwrite ? "dialogPromptAccept" : "dialogPromptCancel");
            QVERIFY(choice);
            QTest::mouseClick(prompt, Qt::LeftButton, {}, TestSupport::quickCenter(choice));
            QVERIFY(!prompt || !prompt->isVisible());
            if (!overwrite)
                enterName(false);
        }
        QTRY_VERIFY(!runtime.documentBusy(before.documentId));
    };
    clickControl(save);
    enterName(false, true);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!runtime.documentBusy(before.documentId));
    QVERIFY(!AudioExporter::presets().contains(name));
    saveAs(true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(presets->property("currentText").toString(), name);
    QCOMPARE(AudioExporter::preset(name).fileName(), QStringLiteral("initial.wav"));
    QVERIFY(remove->isEnabled());
    pasteText(controls.fileName, QStringLiteral("updated.wav"));
    saveAs(false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(AudioExporter::preset(name).fileName(), QStringLiteral("initial.wav"));
    QCOMPARE(controls.fileName->property("text").toString(), QStringLiteral("updated"));
    saveAs(true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(AudioExporter::preset(name).fileName(), QStringLiteral("updated.wav"));
    QCOMPARE(presets->property("currentText").toString(), name);
    clickControl(remove);
    QVERIFY(!AudioExporter::presets().contains(name));
    QVERIFY(!presets->property("model").toStringList().contains(name));
    QVERIFY(!remove->isEnabled());
    clickControl(save);
    QPointer<QQuickWindow> pending;
    QTRY_VERIFY((pending = activePrompt(true)));
    QWindow otherOwner;
    const auto otherContext = SingletonRegistry::createContext();
    {
        const SingletonRegistry::Scope scope(otherContext);
        ObjectContext::bind(&otherOwner);
    }
    const WindowDialogs::DialogExecution otherPrompt(&otherOwner);
    dialog.reject();
    QTRY_VERIFY((!pending || !pending->isVisible()) && !runtime.documentBusy(before.documentId));
    QVERIFY(WindowDialogs::DialogExecution::activeFor(otherContext));
    QVERIFY(started.isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::exportAdvancedLinkOpensTheAdvancedDialog() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    QTemporaryDir output;
    QVERIFY(output.isValid());
    QWindow host;
    host.show();
    AudioExportDialog::openForOwner(AudioExportDialog::Variant::Simple, &host);
    QPointer<AudioExportDialog> simple;
    QTRY_VERIFY((simple = TestSupport::visibleDialogForWindow<AudioExportDialog>(host)));
    QVERIFY(QTest::qWaitForWindowExposed(simple));
    auto controls = ExportControls(*simple);
    QVERIFY(controls.valid());
    QVERIFY(!controls.advanced());
    QSignalSpy started(simple.data(), &AudioExportDialog::exportStarted);
    QVERIFY(simple->isVisible());

    pasteText(controls.directory, output.path());
    pasteText(controls.fileName, QStringLiteral("stems"));
    QVERIFY(chooseOption(controls.mixing, AudioExporterConfig::MO_Separated));
    QCOMPARE(controls.exporter->config().sourceOption(), AudioExporterConfig::SO_All);
    QVERIFY(controls.exporter->config().source().isEmpty());
    QVERIFY(!controls.exporter->warning());
    QCOMPARE(controls.exporter->dryRun(), QStringList({output.filePath("stems_1_Lead.wav"),
                                                       output.filePath("stems_2_Harmony.wav")}));

    const auto configuration = simple->configuration();
    auto *link = exportItem(*simple, "audioExportAdvancedLink");
    QVERIFY(link && link->isVisible());
    const QFontMetricsF linkFont(link->property("font").value<QFont>());
    QCOMPARE_GE(link->property("availableWidth").toReal(),
                linkFont.horizontalAdvance(link->property("text").toString()));
    link->forceActiveFocus(Qt::TabFocusReason);
    clickControl(link);
    QVERIFY(started.isEmpty());
    QTRY_VERIFY(simple.isNull());
    QPointer<AudioExportDialog> advanced;
    QTRY_VERIFY((advanced = TestSupport::visibleDialogForWindow<AudioExportDialog>(host)));
    QVERIFY(QTest::qWaitForWindowExposed(advanced));
    QVERIFY(!exportItem(*advanced, "audioExportAdvancedLink"));
    const auto advancedControls = ExportControls(*advanced);
    QVERIFY(advancedControls.valid() && advancedControls.advanced());
    QCOMPARE(advancedControls.exporter->config(), configuration);
    QCOMPARE(advancedControls.fileName->property("text").toString(), QStringLiteral("stems"));
    QCOMPARE(advancedControls.mixing->property("currentIndex").toInt(),
             int(AudioExporterConfig::MO_Separated));
    QVERIFY(advancedControls.preset->property("count").toInt() >= 6);
    QCOMPARE(advancedControls.tracks->property("count").toInt(), 2);

    QVERIFY(chooseOption(advancedControls.fileType, AudioExporterConfig::FT_Flac));
    QVERIFY(chooseOption(advancedControls.compression, 8));
    const auto advancedConfiguration = advanced->configuration();
    {
        const auto nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restorePicker = qScopeGuard(
            [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled); });
        auto *browse = exportItem(*advanced, "audioExportBrowse");
        QVERIFY(browse);
        browse->forceActiveFocus(Qt::TabFocusReason);
        clickControl(browse);
        QPointer<QQuickWindow> picker;
        QTRY_VERIFY((picker = qobject_cast<QQuickWindow *>(QGuiApplication::modalWindow())) &&
                    picker->transientParent() == advanced.data());
        QVERIFY(advanced->close());
        QTRY_VERIFY(advanced.isNull() && (!picker || !picker->isVisible()));
    }

    AudioExportDialog reopened;
    reopened.setConfiguration(advancedConfiguration);
    const auto reopenedControls = ExportControls(reopened);
    QVERIFY(reopenedControls.valid() && !reopenedControls.advanced());
    QCOMPARE(reopenedControls.fileType->property("currentIndex").toInt(),
             int(AudioExporterConfig::FT_Flac));
    QCOMPARE(reopenedControls.suffix->property("text").toString(), QStringLiteral(".flac"));
    QCOMPARE(reopenedControls.fileName->property("text").toString(), QStringLiteral("stems"));
    QCOMPARE(reopenedControls.mixing->property("currentIndex").toInt(),
             int(AudioExporterConfig::MO_Separated));
    QCOMPARE(reopenedControls.exporter->config().sourceOption(), AudioExporterConfig::SO_All);
    QCOMPARE(reopenedControls.exporter->config().formatCompression(), 8);
}

void ApplicationGuiTests::exportEncoderParametersFollowTheSelectedFormat() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    AudioExportDialog dialog(AudioExportDialog::Variant::Advanced);
    auto controls = ExportControls(dialog);
    QVERIFY(controls.valid());
    QVERIFY(controls.advanced());
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isVisible());

    // WAV names its sample format, which is the bit depth.
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    QCOMPARE(controls.formatOption->property("count").toInt(),
             int(AudioExporterConfig::formatOptionsOfType(AudioExporterConfig::FT_Wav).size()));
    QCOMPARE(controls.exporter->config().formatOption(),
             controls.formatOption->property("currentIndex").toInt());
    // The compression row belongs to FLAC, so it stays hidden for WAV.
    QVERIFY(!controls.compression->isVisible());

    // FLAC adds the compression level.
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Flac));
    QVERIFY(controls.compression->isVisible());
    QCOMPARE(controls.compression->property("count").toInt(), 9);
    QCOMPARE(controls.compression->property("currentIndex").toInt(), 5);
    QVERIFY(chooseOption(controls.compression, 8));
    QCOMPARE(controls.exporter->config().formatCompression(), 8);

    // Ogg Vorbis edits the quality on a 0 to 10 scale.
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_OggVorbis));
    QVERIFY(controls.formatOption->property("acceptsText").toBool());
    QCOMPARE(controls.formatOption->property("currentText").toString(), QStringLiteral("8"));
    QCOMPARE(controls.exporter->config().formatQuality(), 80);
    auto *qualityEdit = choiceEditor(controls.formatOption);
    QVERIFY(qualityEdit);
    pasteText(qualityEdit, QStringLiteral("4"));
    QCOMPARE(controls.exporter->config().formatQuality(), 40);
    // The configuration stays inside the quality scale.
    pasteText(qualityEdit, QStringLiteral("42"));
    QCOMPARE(controls.exporter->config().formatQuality(), 100);

    // MP3 offers the bitrates that the sample rate supports.
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Mp3));
    QVERIFY(!controls.formatOption->property("acceptsText").toBool());
    QCOMPARE(controls.formatOption->property("count").toInt(),
             int(AudioExporterConfig::mp3BitratesForSampleRate(44100.0).size()));
    QCOMPARE(controls.formatOption->property("currentText").toString(),
             AudioExportDialog::tr("%1 kbps").arg(320));
    QCOMPARE(controls.exporter->config().formatBitrate(), 320);
    auto *sampleRateEdit = choiceEditor(controls.sampleRate);
    QVERIFY(sampleRateEdit);
    pasteText(sampleRateEdit, QStringLiteral("8000"));
    QCOMPARE(controls.exporter->config().formatSampleRate(), 8000.0);
    QCOMPARE(controls.formatOption->property("count").toInt(),
             int(AudioExporterConfig::mp3BitratesForSampleRate(8000.0).size()));
    QVERIFY(controls.exporter->config().formatBitrate() <= 64);
    QCOMPARE(controls.formatOption->property("currentText").toString(),
             AudioExportDialog::tr("%1 kbps").arg(controls.exporter->config().formatBitrate()));
}

void ApplicationGuiTests::exportWarningCardShowsTheActiveWarnings() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    AudioExportDialog dialog;
    ExportControls controls(dialog);
    QVERIFY(controls.valid());
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isVisible());

    QVERIFY(!controls.warningCard->isVisible());
    QVERIFY(controls.warningText->property("text").toString().isEmpty());
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Mp3));
    QVERIFY(controls.warningCard->isVisible());
    QCOMPARE(controls.warningText->property("text").toString(),
             AudioExporter::warningText(AudioExporter::W_LossyFormat).join(QLatin1Char('\n')));
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    QVERIFY(!controls.warningCard->isVisible());
}

void ApplicationGuiTests::canceledExportConfigurationDoesNotPersist() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    QTemporaryDir output;
    QVERIFY(output.isValid());
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    QVariantMap originalConfiguration;
    {
        AudioExportDialog dialog;
        ExportControls controls(dialog);
        QVERIFY(controls.valid());
        originalConfiguration = controls.exporter->config().toVariantMap();
        QSignalSpy started(&dialog, &AudioExportDialog::exportStarted);
        QSignalSpy rejected(&dialog, &QuickFormDialog::rejected);
        dialog.show();
        dialog.requestActivate();
        QTRY_VERIFY(dialog.isVisible());

        pasteText(controls.directory, output.path());
        pasteText(controls.fileName, QStringLiteral("discard-me.wav"));
        QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Flac));
        QVERIFY(chooseOption(controls.mixing, AudioExporterConfig::MO_Separated));
        QVERIFY(controls.exporter->config().toVariantMap() != originalConfiguration);
        clickControl(controls.cancel);
        QTRY_VERIFY(!dialog.isVisible());
        QCOMPARE(rejected.count(), 1);
        QCOMPARE(started.count(), 0);
    }

    AudioExportDialog reopened;
    ExportControls controls(reopened);
    QVERIFY(controls.valid());
    reopened.show();
    reopened.requestActivate();
    QTRY_VERIFY(reopened.isVisible());
    QCOMPARE(controls.exporter->config().toVariantMap(), originalConfiguration);
    // The simple dialog keeps the name empty and shows the project name as its
    // placeholder, so a reopened dialog asks for a name again.
    QVERIFY(controls.fileName->property("text").toString().isEmpty());
    QVERIFY(!controls.fileName->property("placeholderText").toString().isEmpty());
    QCOMPARE(controls.suffix->property("text").toString(), QStringLiteral(".wav"));
    QCOMPARE(controls.directory->property("text").toString(),
             originalConfiguration.value("fileDirectory").toString());
    QCOMPARE(controls.fileType->property("currentIndex").toInt(),
             originalConfiguration.value("fileType").toInt());
    QCOMPARE(controls.mixing->property("currentIndex").toInt(),
             originalConfiguration.value("mixingOption").toInt());
    QCOMPARE(runtime.documentVersion(), before);
    const auto afterSettings = runtime.settings().getSettings();
    QVERIFY(afterSettings && afterSettings.get().audio == settings.get().audio);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(QDir(output.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
}

void ApplicationGuiTests::audioExportProgressFollowsTheTaskOutcome_data() {
    QTest::addColumn<bool>("clipping");
    QTest::addColumn<QString>("outcome");
    QTest::addColumn<bool>("closeWindow");
    QTest::addColumn<bool>("separated");
    QTest::addColumn<bool>("cancelWithEnter");
    QTest::newRow("clean") << false << QStringLiteral("success") << true << false << false;
    QTest::newRow("clipping-warning") << true << QStringLiteral("success") << false << false << false;
    QTest::newRow("clipping-in-selected-track")
        << true << QStringLiteral("success") << false << true << false;
    QTest::newRow("cancel-rendering") << false << QStringLiteral("cancel") << false << false << false;
    QTest::newRow("close-during-rendering")
        << false << QStringLiteral("cancel") << true << false << false;
    QTest::newRow("cancel-with-default-button")
        << false << QStringLiteral("cancel") << false << false << true;
    QTest::newRow("publication-blocked")
        << false << QStringLiteral("failure") << false << false << false;
}

void ApplicationGuiTests::audioExportProgressFollowsTheTaskOutcome() {
    QFETCH(bool, clipping);
    QFETCH(QString, outcome);
    QFETCH(bool, closeWindow);
    QFETCH(bool, separated);
    QFETCH(bool, cancelWithEnter);
    resetExportPreferences();
    using Audio::Internal::AudioExportProgressDialog;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto inputPath = directory.filePath(QStringLiteral("input.wav"));
    const auto error = createWaveFixture(inputPath);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QByteArray existingContents = "Preserve this file until export is confirmed";
    // Filled from the planned paths below: the separated mix tags each file with its
    // track, so the exported name is only known once the dialog composes it.
    QString outputPath;
    const auto readExisting = [&] {
        QFile file(outputPath);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    auto &runtime = *context->m_coreRuntime;
    const auto originalSettings = runtime.settings().getSettings();
    QVERIFY(originalSettings);
    const auto releaseAudio = qScopeGuard([&] {
        runtime.settings().updateAudio({}, originalSettings.get().audio);
        const auto reset = runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        QTest::qVerify(bool(reset), "document reset", "release the temporary audio document",
                       __FILE__, __LINE__);
        const auto finished = QTest::qWaitFor([] { return taskManager->tasks().isEmpty(); }, 10000);
        QTest::qVerify(finished, "audio tasks finished", "release the audio export fixture",
                       __FILE__, __LINE__);
        if (QTest::currentTestFailed()) {
            directory.setAutoRemove(false);
            qWarning() << "Audio export fixture retained at" << directory.path();
        }
    });
    auto draft = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Audio export");
    track.gain = clipping ? 12.0 : 0.0;
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Audio;
    clip.properties.name = QStringLiteral("Audio fixture");
    clip.properties.gain = clipping ? 12.0 : 0.0;
    clip.properties.length = 480;
    clip.properties.clipLen = 480;
    clip.audioPath = inputPath;
    track.clips.append(clip);
    if (separated)
        draft.tracks.append(Automation::TrackDraftDto{.name = QStringLiteral("Unselected")});
    draft.tracks.append(track);
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), draft));
    auto *sourceTrack = appModel->tracks().last();
    const Automation::TrackId sourceId(sourceTrack->id());
    auto *audio = qobject_cast<AudioClip *>(*sourceTrack->clips().begin());
    QVERIFY(audio);
    QTRY_VERIFY(audio->audioInfo().frames > 0 && !audio->audioInfo().peakCache.isEmpty() &&
                taskManager->tasks().isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto contentBefore = TestSupport::projectSnapshot(*context->m_appModel);

    AudioExportDialog dialog(AudioExportDialog::Variant::Advanced);
    ExportControls controls(dialog);
    QVERIFY(controls.valid());
    QVERIFY(controls.advanced());
    auto *start = exportButton(dialog, AudioExportDialog::tr("Export"));
    QVERIFY(start);
    auto *keepOpen = exportItem(dialog, "audioExportKeepOpen");
    QVERIFY(keepOpen);
    QVERIFY(!keepOpen->property("checked").toBool());
    QSignalSpy succeeded(&dialog, &AudioExportDialog::exportFinished);
    QSignalSpy started(&dialog, &AudioExportDialog::exportStarted);
    QSignalSpy failed(&dialog, &AudioExportDialog::exportFailed);
    QSignalSpy canceled(&dialog, &AudioExportDialog::exportCanceled);
    QSignalSpy dismissed(&dialog, &AudioExportDialog::exportDismissed);
    QSignalSpy accepted(&dialog, &QuickFormDialog::accepted);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    QVERIFY(chooseOption(controls.mixing, separated ? AudioExporterConfig::MO_Separated
                                                    : AudioExporterConfig::MO_Mixed));
    QVERIFY(chooseOption(controls.source,
                         separated ? AudioExporterConfig::SO_Custom : AudioExporterConfig::SO_All));
    if (separated) {
        clickControl(exportItem(dialog, "audioExportTrack-1"));
        QCOMPARE(controls.exporter->config().source(), QList<int>{1});
    }
    pasteText(controls.directory, directory.path());
    pasteText(controls.fileName, QStringLiteral("exported.wav"));
    const auto planned = controls.exporter->dryRun();
    QCOMPARE(planned.size(), 1);
    outputPath = planned.first();
    QFile existing(outputPath);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write(existingContents), existingContents.size());
    existing.close();
    // Reapply the configuration so the preview sees the file that now exists there.
    controls.exporter->setConfig(controls.exporter->config());
    QVERIFY(controls.exporter->warning() & AudioExporter::W_WillOverwrite);
    const bool verifyOverwriteRejection = outcome == QStringLiteral("success") && !clipping;
    if (verifyOverwriteRejection) {
        inspectExportPlan(dialog, {outputPath}, AudioExporter::W_WillOverwrite);
        if (QTest::currentTestFailed())
            return;
    }
    QCOMPARE(readExisting(), existingContents);
    QCOMPARE(runtime.documentVersion(), before);

    const auto answerOverwrite = [&](bool allow) {
        clickControl(start);
        MessageDialog *warning = nullptr;
        QTRY_VERIFY((warning = TestSupport::visibleDialogForWindow<MessageDialog>(dialog)));
        QVERIFY(warning->message().contains(AudioExportDialog::tr("Continue to export?")));
        QCOMPARE(warning->modality(), Qt::WindowModal);
        QVERIFY(runtime.documentBusy(before.documentId));
        QVERIFY(started.isEmpty());
        QCOMPARE(readExisting(), existingContents);
        const auto choice = AudioExportDialog::tr(allow ? "Continue" : "Cancel");
        QVERIFY(TestSupport::clickDialogButton(*warning, choice));
    };
    if (verifyOverwriteRejection) {
        answerOverwrite(false);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(!runtime.documentBusy(before.documentId));
        QVERIFY(started.isEmpty());
        QVERIFY(dialog.isVisible());
        QCOMPARE(readExisting(), existingContents);
        QCOMPARE(runtime.documentVersion(), before);
    }

    QPointer<AudioExportProgressDialog> progress;
    bool observedRunningWindow = false;
    connect(&dialog, &AudioExportDialog::exportStarted, &dialog, [&] {
        for (auto *window : QGuiApplication::topLevelWindows()) {
            if (auto *candidate = qobject_cast<AudioExportProgressDialog *>(window))
                progress = candidate;
        }
        QVERIFY(progress);
        QCOMPARE(progress->modality(), Qt::WindowModal);
        QCOMPARE(progress->transientParent(), dialog.transientParent() ? dialog.transientParent()
                                                                       : &dialog);
    });
    const auto releaseProgress = qScopeGuard([&] {
        if (progress)
            delete progress.data();
    });
    QTimer deadline;
    deadline.setSingleShot(true);
    bool timedOut = false;
    connect(&deadline, &QTimer::timeout, &dialog, [&] {
        timedOut = true;
        controls.exporter->cancel();
    });
    bool interrupted = false;
    bool checkedSource = false;
    if (separated) {
        connect(controls.exporter, &AudioExporter::clippingDetected, &dialog, [&] {
            if (!checkedSource) {
                auto edit = commandContext();
                edit.source = Automation::InvocationSource::PublicJsonRpc;
                const auto removal = runtime.project().removeTracks(edit, {sourceId});
                QVERIFY(!removal);
                QCOMPARE(removal.getError().code, Automation::AutomationErrorCode::Busy);
                checkedSource = true;
            }
        });
    }
    const auto backupPath = directory.filePath(QStringLiteral("previous-export.wav"));
    connect(controls.exporter, &AudioExporter::progressChanged, &dialog, [&](double value, int) {
        if (!observedRunningWindow && progress && !progress->isTerminal() && progress->isVisible()) {
            observedRunningWindow = true;
            auto *folder = exportButton(*progress, AudioExportProgressDialog::tr("Open Folder"));
            auto *close = exportButton(*progress, AudioExportProgressDialog::tr("Close"));
            QVERIFY(folder && !folder->isEnabled());
            QVERIFY(close && !close->isEnabled());
        }
        if (outcome == QStringLiteral("success") || interrupted || value <= 0 || value >= 1)
            return;
        interrupted = true;
        QVERIFY(progress && progress->isVisible());
        if (outcome == QStringLiteral("cancel")) {
            QPointer<QQuickItem> cancel =
                exportButton(*progress, AudioExportProgressDialog::tr("Cancel"));
            QVERIFY(cancel && cancel->isEnabled());
            if (closeWindow) {
                progress->close();
                QVERIFY(progress && progress->isVisible());
            } else if (cancelWithEnter) {
                QTest::keyClick(progress, Qt::Key_Return);
            } else {
                clickControl(cancel);
            }
            QVERIFY(!cancel || !cancel->isEnabled());
        } else {
            // Occupy the destination after rendering starts; publication must preserve it.
            QVERIFY(QFile::rename(outputPath, backupPath));
            QVERIFY(QDir().mkdir(outputPath));
            QFile marker(QDir(outputPath).filePath(QStringLiteral("keep.txt")));
            QVERIFY(marker.open(QIODevice::WriteOnly));
            QCOMPARE(marker.write("Keep this directory"), qint64{19});
        }
    });
    const auto verifyTaskCleanup = [&](Automation::AutomationTaskState expected) {
        QTRY_VERIFY(taskManager->tasks().isEmpty());
        const auto tasks = runtime.tasks().listTasks(before.documentId);
        QVERIFY(tasks);
        bool found = false;
        for (const auto &task : tasks.get()) {
            if (task.operationId != Automation::OperationIds::exports::audio::start)
                continue;
            QCOMPARE(task.state, expected);
            auto query = commandContext();
            query.validateOnly = true;
            const auto cleanup = runtime.audioExports().cleanup(query, task.taskId);
            QVERIFY(cleanup);
            QVERIFY(!cleanup.get().changed);
            found = true;
        }
        QVERIFY(found);
    };
    answerOverwrite(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(started.size(), 1);
    deadline.start(15000);
    QTRY_VERIFY_WITH_TIMEOUT(!progress || progress->isTerminal() || timedOut, 15000);
    deadline.stop();
    QVERIFY(observedRunningWindow);
    QVERIFY2(!timedOut, "The audio export did not reach a terminal state");
    if (outcome != QStringLiteral("success")) {
        QVERIFY(interrupted);
        QVERIFY(succeeded.isEmpty());
        if (outcome == QStringLiteral("cancel")) {
            QCOMPARE(canceled.size(), 1);
            QVERIFY(failed.isEmpty());
            QCOMPARE(readExisting(), existingContents);
        } else {
            QVERIFY(progress);
            QCOMPARE(failed.size(), 1);
            QVERIFY(canceled.isEmpty());
            QVERIFY(!controls.exporter->errorString().isEmpty());
            QVERIFY(
                progress->title().contains(AudioExportProgressDialog::tr("Export failed")));
            QCOMPARE(progress->taskStatus(), TaskGlobal::Error);
            QVERIFY(progress->phase().contains(controls.exporter->errorString()));
            QFile backup(backupPath);
            QVERIFY(backup.open(QIODevice::ReadOnly));
            QCOMPARE(backup.readAll(), existingContents);
            QVERIFY(QFileInfo(QDir(outputPath).filePath(QStringLiteral("keep.txt"))).isFile());
            QTest::keyClick(progress, Qt::Key_Escape);
        }
        QTRY_VERIFY(progress.isNull() && dialog.isVisible());
        QCOMPARE(dismissed.size(), 1);
        QVERIFY(accepted.isEmpty());
        QVERIFY(QDir(directory.path())
                    .entryList({QStringLiteral("*.exporting")}, QDir::Files | QDir::Hidden)
                    .isEmpty());
        verifyTaskCleanup(outcome == QStringLiteral("cancel")
                              ? Automation::AutomationTaskState::Canceled
                              : Automation::AutomationTaskState::Failed);
        if (outcome == QStringLiteral("failure")) {
            pasteText(controls.fileName, QStringLiteral("retry.wav"));
            clickControl(start);
            QTRY_COMPARE_WITH_TIMEOUT(succeeded.size(), 1, 15000);
            QCOMPARE(started.size(), 2);
            QVERIFY(QFileInfo(directory.filePath(QStringLiteral("retry.wav"))).size() > 44);
            QVERIFY(progress);
            progress->close();
            QCOMPARE(accepted.size(), 1);
        }
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBefore);
        QVERIFY(!historyManager->canUndo());
        return;
    }
    QVERIFY(progress);
    QVERIFY2(failed.isEmpty(), qPrintable(controls.exporter->errorString()));
    QCOMPARE(succeeded.size(), 1);
    QVERIFY(!dialog.isVisible());
    QVERIFY(progress->isVisible());
    QVERIFY(!progress->isModal());
    QCOMPARE(progress->color(), dialog.color());
    QVERIFY(progress->title().contains(AudioExportProgressDialog::tr("Export finished")));
    auto *indicator = exportItem(*progress, "audioExportProgress");
    QVERIFY(indicator);
    QCOMPARE(indicator->property("value").toReal(), 100.0);
    QCOMPARE(indicator->property("taskStatus").toInt(),
             clipping ? TaskGlobal::Warning : TaskGlobal::Normal);
    auto *warnings = exportItem(*progress, "audioExportWarnings");
    QVERIFY(warnings);
    if (clipping) {
        QVERIFY(warnings->property("count").toInt() > 0);
        const auto message =
            separated ? AudioExportProgressDialog::tr("Clipping is detected in track %L1 \"%2\"")
                            .arg(2)
                            .arg(track.name)
                      : AudioExportProgressDialog::tr("Clipping is detected");
        QVERIFY(progress->warnings().contains(message));
        auto *toggle = exportItem(*progress, "audioExportWarningsToggle");
        QVERIFY(toggle);
        QVERIFY(!warnings->isVisible());
        clickControl(toggle);
        QVERIFY(warnings->isVisible());
        clickControl(toggle);
        QVERIFY(!warnings->isVisible());
    } else {
        QCOMPARE(warnings->property("count").toInt(), 0);
    }
    auto *close = exportButton(*progress, AudioExportProgressDialog::tr("Close"));
    QVERIFY(close && close->isVisible() && close->isEnabled());
    QVERIFY(!exportButton(*progress, AudioExportProgressDialog::tr("Cancel")));
    QVERIFY(QFileInfo(outputPath).isFile());
    QVERIFY(QFileInfo(outputPath).size() > 44);
    verifyTaskCleanup(Automation::AutomationTaskState::Succeeded);
    if (closeWindow)
        progress->close();
    else
        clickControl(close);
    QCOMPARE(dismissed.size(), 1);
    QCOMPARE(accepted.size(), 1);
    QTRY_VERIFY(progress.isNull());
    QVERIFY(!dialog.isVisible());
    if (separated)
        QVERIFY(checkedSource);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), contentBefore);
    QVERIFY(!historyManager->canUndo());
}
