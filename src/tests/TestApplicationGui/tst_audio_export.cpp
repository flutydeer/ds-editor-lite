#include "tst_application_gui.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Modules/Audio/AudioSettings.h"
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Dialogs/Audio/AudioExportProgressDialog.h"
#include "UI/Dialogs/Audio/AudioExportView.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "../TestSupport/QuickItems.h"

#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Controls/Button.h>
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
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QKeySequence>
#include <QPushButton>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTimer>
#include <QQuickWindow>
#include <QMessageBox>
#include <QtTest/QTest>

#include <sndfile.h>

#include <array>
#include <utility>

namespace {
    using Audio::AudioExporter;
    using Audio::AudioExporterConfig;

    QQuickItem *exportItem(QWidget &dialog, const QString &name) {
        auto *view = dialog.findChild<Audio::Internal::AudioExportView *>();
        return view ? TestSupport::findQuickItem(
                          view->rootObject(),
                          [&](QQuickItem *item) { return item->objectName() == name; })
                    : nullptr;
    }

    QQuickWidget *hostFor(QQuickItem *item) {
        for (auto *widget : QApplication::allWidgets()) {
            auto *quick = qobject_cast<QQuickWidget *>(widget);
            if (quick && quick->quickWindow() == item->window())
                return quick;
        }
        return nullptr;
    }

    void clickControl(QQuickItem *item, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QVERIFY(item);
        auto *host = hostFor(item);
        QVERIFY(host);
        QTest::mouseClick(host, Qt::LeftButton, modifiers, TestSupport::quickCenter(item), 0);
    }

    void clickFooter(QPushButton *button) {
        QVERIFY(button);
        auto *window = button->window()->windowHandle();
        QVERIFY(window);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          window->mapFromGlobal(button->mapToGlobal(button->rect().center())), 0);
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
              cancel(dialog.findChild<QPushButton *>("audioExportCancel")),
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
        QPushButton *cancel;
        AudioExporter *exporter;
    };

    // The dialog starts from the recorded configuration, so each case has to
    // reset it to make the defaults predictable.
    void resetExportPreferences() {
        AudioSettings::setAudioExporterLastConfig({});
    }

    void pasteText(QQuickItem *edit, const QString &text) {
        QVERIFY(edit);
        auto *host = hostFor(edit);
        QVERIFY(host);
        host->setFocus();
        edit->forceActiveFocus();
        QApplication::clipboard()->setText(text);
        QTest::keySequence(host, QKeySequence::SelectAll);
        QTest::keySequence(host, QKeySequence::Paste);
    }

    QQuickItem *choiceEditor(QQuickItem *choice) {
        return choice->property("editor").value<QQuickItem *>();
    }

    bool chooseOption(QQuickItem *combo, int index) {
        auto *host = hostFor(combo);
        if (!host)
            return false;
        host->setFocus();
        combo->forceActiveFocus();
        QTest::keyClick(host, Qt::Key_Home);
        for (int i = 0; i < index && combo->property("currentIndex").toInt() != index; ++i)
            QTest::keyClick(host, Qt::Key_Down);
        return combo->property("currentIndex").toInt() == index;
    }

    QPushButton *exportButton(QWidget *parent, const QString &text) {
        for (auto *button : parent->findChildren<QPushButton *>()) {
            if (button->text() == text)
                return button;
        }
        return nullptr;
    }

    void inspectExportPlan(AudioExportDialog &dialog, const QStringList &expectedFiles,
                           AudioExporter::Warning expectedWarnings) {
        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        QVERIFY(runtime);
        const auto document = runtime->documentVersion().documentId;
        bool inspected = false;
        QTimer inspect;
        inspect.setInterval(10);
        QObject::connect(&inspect, &QTimer::timeout, &dialog, [&] {
            QPointer<QDialog> preview = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!preview || preview->windowTitle() != AudioExportDialog::tr("Dry Run"))
                return;
            inspect.stop();
            const auto close = qScopeGuard([&] {
                if (preview && preview->isVisible())
                    preview->reject();
            });
            QCOMPARE(preview->parentWidget(), &dialog);
            QCOMPARE(preview->windowModality(), Qt::WindowModal);
            QVERIFY(runtime->documentBusy(document));
            auto *files = exportItem(*preview, "audioExportPlanFiles");
            auto *warnings = exportItem(*preview, "audioExportPlanWarnings");
            QVERIFY(files);
            QCOMPARE(files->property("count").toInt(), expectedFiles.size());
            for (int i = 0; i < expectedFiles.size(); ++i) {
                auto *entry = exportItem(*preview, QStringLiteral("audioExportPlanFile-%1").arg(i));
                QVERIFY(entry);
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
                    auto *entry =
                        exportItem(*preview, QStringLiteral("audioExportPlanWarning-%1").arg(i));
                    QVERIFY(entry);
                    QCOMPARE(entry->property("text").toString(), messages.at(i));
                }
            }
            auto *ok = exportItem(*preview, "audioExportPlanOkay");
            QVERIFY(ok);
            clickControl(ok);
            inspected = true;
        });
        auto *dryRun = exportButton(&dialog, AudioExportDialog::tr("Dry &Run"));
        QVERIFY(dryRun);
        inspect.start();
        clickFooter(dryRun);
        QVERIFY(inspected);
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
    dialog.activateWindow();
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

    auto *browse = exportItem(dialog, "audioExportBrowse");
    QVERIFY(browse);
    const QDir canonicalOutput(QFileInfo(output.path()).canonicalFilePath());
    const auto chooseDirectory = [&](bool cancel) {
        bool entered = false;
        QTimer answer;
        answer.setSingleShot(true);
        connect(&answer, &QTimer::timeout, &dialog, [&] {
            QPointer<QFileDialog> picker =
                qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(picker);
            const auto close = qScopeGuard([&] {
                if (picker && picker->isVisible())
                    picker->reject();
            });
            entered = true;
            QCOMPARE(picker->acceptMode(), QFileDialog::AcceptOpen);
            QCOMPARE(picker->fileMode(), QFileDialog::Directory);
            if (cancel)
                return;
            picker->setDirectory(canonicalOutput.path());
            auto *buttons = picker->findChild<QDialogButtonBox *>();
            QVERIFY(buttons);
            QAbstractButton *choose = nullptr;
            for (auto *button : buttons->buttons()) {
                if (buttons->buttonRole(button) == QDialogButtonBox::AcceptRole) {
                    choose = button;
                    break;
                }
            }
            QVERIFY(choose && choose->isEnabled());
            QTest::mouseClick(choose, Qt::LeftButton);
        });
        answer.start(0);
        clickControl(browse);
        QVERIFY(entered);
    };
    const auto beforeBrowse = controls.exporter->config();
    chooseDirectory(true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(controls.exporter->config(), beforeBrowse);
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Flac));
    for (const auto mixing : {AudioExporterConfig::MO_Mixed, AudioExporterConfig::MO_Separated}) {
        QVERIFY(chooseOption(controls.mixing, mixing));
        chooseDirectory(false);
        if (QTest::currentTestFailed())
            return;
        pasteText(controls.fileName, QStringLiteral("chosen"));
        QCOMPARE(controls.fileType->property("currentIndex").toInt(),
                 int(AudioExporterConfig::FT_Flac));
        QCOMPARE(QDir::cleanPath(controls.directory->property("text").toString()),
                 QDir::cleanPath(canonicalOutput.path()));
        const auto expectedFiles =
            mixing == AudioExporterConfig::MO_Mixed
                ? QStringList{canonicalOutput.filePath(QStringLiteral("chosen.flac"))}
                : QStringList{canonicalOutput.filePath(QStringLiteral("chosen_1_Lead.flac")),
                              canonicalOutput.filePath(QStringLiteral("chosen_2_Harmony.flac"))};
        QCOMPARE(controls.exporter->dryRun(), expectedFiles);
    }

    QCOMPARE(started.count(), 0);
    QCOMPARE(runtime.documentVersion(), before);
    const auto afterSettings = runtime.settings().getSettings();
    QVERIFY(afterSettings && afterSettings.get().audio == settings.get().audio);
    QVERIFY(!historyManager->canUndo());
    QVERIFY(QDir(output.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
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
    dialog.activateWindow();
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
    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime.settings().updateAudio({}, settings.get().audio));
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
    });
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
    const QString name = QStringLiteral("Export preset from the dialog");
    QVERIFY(!AudioExporter::presets().contains(name));
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    pasteText(controls.fileName, QStringLiteral("initial.wav"));
    const auto activePrompt = [&](bool naming) -> QQuickWindow * {
        auto *prompt = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
        return prompt && prompt == QGuiApplication::modalWindow() && prompt->isExposed() &&
                       prompt->transientParent() == dialog.windowHandle() &&
                       prompt->objectName() == QStringLiteral("dialogPrompt") &&
                       prompt->property("naming").toBool() == naming ? prompt : nullptr;
    };
    const auto enterName = [&](bool accept) {
        QPointer<QQuickWindow> prompt;
        QTRY_VERIFY((prompt = activePrompt(true)));
        auto *field = prompt->findChild<QQuickItem *>("dialogPresetName");
        QVERIFY(field);
        QTRY_VERIFY(field->hasActiveFocus());
        QVERIFY(runtime.documentBusy(before.documentId));
        if (accept) {
            QApplication::clipboard()->setText(name);
            QTest::keySequence(prompt, QKeySequence::SelectAll);
            QTest::keySequence(prompt, QKeySequence::Paste);
            QCOMPARE(field->property("text").toString(), name);
            QTest::keyClick(prompt, Qt::Key_Return);
        } else {
            QTest::keyClick(prompt, Qt::Key_Escape);
        }
        QTRY_VERIFY(!prompt || !prompt->isVisible());
    };
    const auto saveAs = [&](bool acceptName, QMessageBox::StandardButton overwrite) {
        const bool existing = AudioExporter::presets().contains(name);
        clickControl(save);
        enterName(acceptName);
        if (QTest::currentTestFailed())
            return;
        if (acceptName && existing) {
            QPointer<QQuickWindow> prompt;
            QTRY_VERIFY((prompt = activePrompt(false)));
            QVERIFY(runtime.documentBusy(before.documentId));
            auto *choice = prompt->findChild<QQuickItem *>(
                overwrite == QMessageBox::Yes ? "dialogPromptAccept" : "dialogPromptCancel");
            QVERIFY(choice);
            QTest::mouseClick(prompt, Qt::LeftButton, {}, TestSupport::quickCenter(choice));
            QTRY_VERIFY(!prompt || !prompt->isVisible());
            if (overwrite != QMessageBox::Yes)
                enterName(false);
        }
        QTRY_VERIFY(!runtime.documentBusy(before.documentId));
    };
    clickControl(save);
    {
        QPointer<QQuickWindow> prompt;
        QTRY_VERIFY((prompt = activePrompt(true)));
        auto *theme = ThemeManager::instance();
        const auto previousTheme = theme->currentThemeId();
        const auto restoreTheme = qScopeGuard([&] { theme->applyThemePreference(previousTheme); });
        const auto previousColor = prompt->color();
        const auto alternateTheme = previousTheme == ThemeIds::defaultThemeId()
                                        ? ThemeIds::lightThemeId()
                                        : ThemeIds::defaultThemeId();
        QVERIFY(theme->applyTheme(alternateTheme));
        QTRY_COMPARE(prompt->color(), dialog.palette().color(dialog.backgroundRole()));
        QVERIFY(prompt->color() != previousColor);
        QVERIFY(prompt->isVisible());
    }
    enterName(false);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!runtime.documentBusy(before.documentId));
    QVERIFY(!AudioExporter::presets().contains(name));
    saveAs(true, QMessageBox::Yes);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(presets->property("currentText").toString(), name);
    QCOMPARE(AudioExporter::preset(name).fileName(), QStringLiteral("initial.wav"));
    QVERIFY(remove->isEnabled());
    pasteText(controls.fileName, QStringLiteral("updated.wav"));
    saveAs(true, QMessageBox::No);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(AudioExporter::preset(name).fileName(), QStringLiteral("initial.wav"));
    QCOMPARE(controls.fileName->property("text").toString(), QStringLiteral("updated"));
    saveAs(true, QMessageBox::Yes);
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
    QWidget otherOwner;
    const auto otherContext = SingletonRegistry::createContext();
    {
        const SingletonRegistry::Scope scope(otherContext);
        ObjectContext::bind(&otherOwner);
    }
    const WindowDialogs::DialogExecution otherPrompt(&otherOwner);
    dialog.reject();
    QTRY_VERIFY(!pending || !pending->isVisible());
    QTRY_VERIFY(!runtime.documentBusy(before.documentId));
    QVERIFY(WindowDialogs::DialogExecution::activeFor(otherContext));
    QVERIFY(started.isEmpty());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::exportDialogsShareOneConfiguration() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();
    QTemporaryDir output;
    QVERIFY(output.isValid());
    AudioExportDialog simple;
    auto controls = ExportControls(simple);
    QVERIFY(controls.valid());
    QVERIFY(!controls.advanced());
    QSignalSpy started(&simple, &AudioExportDialog::exportStarted);
    simple.show();
    simple.activateWindow();
    QTRY_VERIFY(simple.isVisible());

    pasteText(controls.directory, output.path());
    pasteText(controls.fileName, QStringLiteral("stems"));
    QVERIFY(chooseOption(controls.mixing, AudioExporterConfig::MO_Separated));
    QCOMPARE(controls.exporter->config().sourceOption(), AudioExporterConfig::SO_All);
    QVERIFY(controls.exporter->config().source().isEmpty());
    QVERIFY(!controls.exporter->warning());
    QCOMPARE(controls.exporter->dryRun(), QStringList({output.filePath("stems_1_Lead.wav"),
                                                       output.filePath("stems_2_Harmony.wav")}));

    // The advanced dialog opens on the configuration of the simple one.
    AudioExportDialog advanced(AudioExportDialog::Variant::Advanced);
    auto advancedControls = ExportControls(advanced);
    QVERIFY(advancedControls.valid());
    QVERIFY(advancedControls.advanced());
    advanced.setConfiguration(simple.configuration());
    advanced.show();
    advanced.activateWindow();
    QTRY_VERIFY(advanced.isVisible());
    QCOMPARE(advancedControls.exporter->config(), controls.exporter->config());
    QCOMPARE(advancedControls.fileName->property("text").toString(), QStringLiteral("stems"));
    QCOMPARE(advancedControls.mixing->property("currentIndex").toInt(),
             int(AudioExporterConfig::MO_Separated));
    QVERIFY(advancedControls.preset->property("count").toInt() >= 6);
    QCOMPARE(advancedControls.tracks->property("count").toInt(), 2);

    // A choice made there reaches the simple dialog, which keeps its own rows.
    QVERIFY(chooseOption(advancedControls.fileType, AudioExporterConfig::FT_Mp3));
    simple.setConfiguration(advanced.configuration());
    QCOMPARE(controls.fileType->property("currentIndex").toInt(), int(AudioExporterConfig::FT_Mp3));
    QCOMPARE(controls.suffix->property("text").toString(), QStringLiteral(".mp3"));
    QCOMPARE(controls.fileName->property("text").toString(), QStringLiteral("stems"));
    QCOMPARE(controls.mixing->property("currentIndex").toInt(),
             int(AudioExporterConfig::MO_Separated));
    QCOMPARE(controls.exporter->config().sourceOption(), AudioExporterConfig::SO_All);
    QCOMPARE(started.count(), 0);
}

void ApplicationGuiTests::exportAdvancedLinkOpensTheAdvancedDialog() {
    createExportTracks();
    if (QTest::currentTestFailed())
        return;
    resetExportPreferences();

    // The dialogs are opened the way the menu does: heap allocated, window modal
    // and deleted on close.
    QWidget host;
    host.show();
    for (int round = 0; round < 3; ++round) {
        const auto simple = new AudioExportDialog(&host);
        simple->setAttribute(Qt::WA_DeleteOnClose);
        QPointer<AudioExportDialog> simpleGuard(simple);
        simple->open();
        QTRY_VERIFY(simpleGuard && simpleGuard->isVisible());

        auto *link = exportItem(*simple, "audioExportAdvancedLink");
        QVERIFY(link);
        QVERIFY(link->isVisible());
        QVERIFY(!exportItem(*simple, "audioExportPreset"));

        clickControl(link);
        QTRY_VERIFY(!simpleGuard || !simpleGuard->isVisible());

        AudioExportDialog *advanced = nullptr;
        for (auto *candidate : host.findChildren<AudioExportDialog *>()) {
            if (candidate->isVisible() && exportItem(*candidate, "audioExportPreset"))
                advanced = candidate;
        }
        QVERIFY(advanced);
        QVERIFY(!exportItem(*advanced, "audioExportAdvancedLink"));
        advanced->close();
        QTRY_VERIFY(!advanced->isVisible());
    }
    QTRY_VERIFY(host.findChildren<AudioExportDialog *>().isEmpty());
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
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isVisible());

    // WAV names its sample format, which is the bit depth.
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Wav));
    QCOMPARE(controls.formatOption->property("count").toInt(),
             int(AudioExporterConfig::formatOptionsOfType(AudioExporterConfig::FT_Wav).size()));
    QCOMPARE(controls.exporter->config().formatOption(),
             controls.formatOption->property("currentIndex").toInt());
    // The compression row belongs to FLAC, so it stays hidden for WAV.
    QVERIFY(!controls.compression->isVisible());

    // FLAC adds the compression level, and the simple mode keeps the value it
    // does not show.
    QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Flac));
    QVERIFY(controls.compression->isVisible());
    QCOMPARE(controls.compression->property("count").toInt(), 9);
    QCOMPARE(controls.compression->property("currentIndex").toInt(), 5);
    QVERIFY(chooseOption(controls.compression, 8));
    QCOMPARE(controls.exporter->config().formatCompression(), 8);
    {
        // The simple variant keeps the stored compression level.
        AudioExportDialog simple;
        simple.setConfiguration(dialog.configuration());
        const auto simpleControls = ExportControls(simple);
        QVERIFY(simpleControls.valid());
        QVERIFY(!simpleControls.advanced());
        QCOMPARE(simpleControls.exporter->config().fileType(), AudioExporterConfig::FT_Flac);
        QCOMPARE(simpleControls.exporter->config().formatCompression(), 8);
    }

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
    dialog.activateWindow();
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
        QSignalSpy rejected(&dialog, &QDialog::rejected);
        dialog.show();
        dialog.activateWindow();
        QTRY_VERIFY(dialog.isVisible());

        pasteText(controls.directory, output.path());
        pasteText(controls.fileName, QStringLiteral("discard-me.wav"));
        QVERIFY(chooseOption(controls.fileType, AudioExporterConfig::FT_Flac));
        QVERIFY(chooseOption(controls.mixing, AudioExporterConfig::MO_Separated));
        QVERIFY(controls.exporter->config().toVariantMap() != originalConfiguration);
        clickFooter(controls.cancel);
        QTRY_VERIFY(!dialog.isVisible());
        QCOMPARE(rejected.count(), 1);
        QCOMPARE(started.count(), 0);
    }

    AudioExportDialog reopened;
    ExportControls controls(reopened);
    QVERIFY(controls.valid());
    reopened.show();
    reopened.activateWindow();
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
    QTest::newRow("clean") << false << QStringLiteral("success") << true << false;
    QTest::newRow("clipping-warning") << true << QStringLiteral("success") << false << false;
    QTest::newRow("clipping-in-selected-track")
        << true << QStringLiteral("success") << false << true;
    QTest::newRow("cancel-rendering") << false << QStringLiteral("cancel") << false << false;
    QTest::newRow("close-during-rendering") << false << QStringLiteral("cancel") << true << false;
    QTest::newRow("publication-blocked") << false << QStringLiteral("failure") << false << false;
}

void ApplicationGuiTests::audioExportProgressFollowsTheTaskOutcome() {
    QFETCH(bool, clipping);
    QFETCH(QString, outcome);
    QFETCH(bool, closeWindow);
    QFETCH(bool, separated);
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
    QTRY_VERIFY(audio->audioInfo().frames > 0 && !audio->audioInfo().peakCache.isEmpty());
    QTRY_VERIFY(taskManager->tasks().isEmpty());
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto contentBefore = TestSupport::projectSnapshot(*context->m_appModel);

    AudioExportDialog dialog(AudioExportDialog::Variant::Advanced);
    ThemeManager::instance()->addStyleRoot(&dialog);
    ExportControls controls(dialog);
    QVERIFY(controls.valid());
    QVERIFY(controls.advanced());
    auto *start = exportButton(&dialog, AudioExportDialog::tr("Export"));
    QVERIFY(start);
    auto *keepOpen = exportItem(dialog, "audioExportKeepOpen");
    QVERIFY(keepOpen);
    QVERIFY(!keepOpen->property("checked").toBool());
    QSignalSpy succeeded(&dialog, &AudioExportDialog::exportFinished);
    QSignalSpy started(&dialog, &AudioExportDialog::exportStarted);
    QSignalSpy failed(&dialog, &AudioExportDialog::exportFailed);
    QSignalSpy canceled(&dialog, &AudioExportDialog::exportCanceled);
    QSignalSpy dismissed(&dialog, &AudioExportDialog::exportDismissed);
    QSignalSpy accepted(&dialog, &QDialog::accepted);
    dialog.show();
    dialog.activateWindow();
    QTRY_VERIFY(dialog.isActiveWindow());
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
    inspectExportPlan(dialog, {outputPath}, AudioExporter::W_WillOverwrite);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(readExisting(), existingContents);
    QCOMPARE(runtime.documentVersion(), before);

    bool allowOverwrite = false;
    int confirmations = 0;
    QTimer answerWarning;
    answerWarning.setInterval(10);
    connect(&answerWarning, &QTimer::timeout, &dialog, [&] {
        QPointer<MessageDialog> warning =
            qobject_cast<MessageDialog *>(QApplication::activeModalWidget());
        if (!warning)
            return;
        answerWarning.stop();
        const auto close = qScopeGuard([&] {
            if (warning && warning->isVisible())
                warning->reject();
        });
        auto *choice =
            exportButton(warning, AudioExportDialog::tr(allowOverwrite ? "Continue" : "Cancel"));
        QCOMPARE(warning->parentWidget(), &dialog);
        QCOMPARE(warning->windowModality(), Qt::WindowModal);
        QVERIFY(choice);
        QCOMPARE(readExisting(), existingContents);
        clickFooter(choice);
        ++confirmations;
    });
    answerWarning.start();
    clickFooter(start);
    QCOMPARE(confirmations, 1);
    QVERIFY(started.isEmpty());
    QVERIFY(dialog.isVisible());
    QCOMPARE(readExisting(), existingContents);
    QCOMPARE(runtime.documentVersion(), before);

    QPointer<AudioExportProgressDialog> progress;
    bool observedRunningWindow = false;
    connect(&dialog, &AudioExportDialog::exportStarted, &dialog, [&] {
        for (auto *window : QApplication::topLevelWidgets()) {
            if (auto *candidate = qobject_cast<AudioExportProgressDialog *>(window))
                progress = candidate;
        }
        QVERIFY(progress);
        QCOMPARE(progress->windowModality(), Qt::WindowModal);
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
        if (progress && !progress->isTerminal() && progress->isVisible())
            observedRunningWindow = true;
        if (outcome == QStringLiteral("success") || interrupted || value <= 0 || value >= 1)
            return;
        interrupted = true;
        QVERIFY(progress && progress->isVisible());
        if (outcome == QStringLiteral("cancel")) {
            QPointer<QPushButton> cancel =
                exportButton(progress, AudioExportProgressDialog::tr("Cancel"));
            QVERIFY(cancel && cancel->isEnabled());
            if (closeWindow) {
                progress->close();
                QVERIFY(progress && progress->isVisible());
            } else {
                clickFooter(cancel);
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
    allowOverwrite = true;
    answerWarning.start();
    clickFooter(start);
    QCOMPARE(confirmations, 2);
    QCOMPARE(started.size(), 1);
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
                progress->windowTitle().contains(AudioExportProgressDialog::tr("Export failed")));
            QCOMPARE(progress->taskStatus(), TaskGlobal::Error);
            QVERIFY(progress->phase().contains(controls.exporter->errorString()));
            QFile backup(backupPath);
            QVERIFY(backup.open(QIODevice::ReadOnly));
            QCOMPARE(backup.readAll(), existingContents);
            QVERIFY(QFileInfo(QDir(outputPath).filePath(QStringLiteral("keep.txt"))).isFile());
            QTest::keyClick(progress, Qt::Key_Escape);
        }
        QTRY_VERIFY(progress.isNull());
        QTRY_VERIFY(dialog.isVisible());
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
            clickFooter(start);
            QTRY_COMPARE_WITH_TIMEOUT(succeeded.size(), 1, 15000);
            QCOMPARE(started.size(), 2);
            QVERIFY(QFileInfo(directory.filePath(QStringLiteral("retry.wav"))).size() > 44);
            for (auto *window : QApplication::topLevelWidgets()) {
                if (auto *result = qobject_cast<AudioExportProgressDialog *>(window))
                    result->close();
            }
            QTRY_COMPARE(accepted.size(), 1);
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
    QCOMPARE(progress->palette().color(QPalette::Window), dialog.palette().color(QPalette::Window));
    QVERIFY(progress->windowTitle().contains(AudioExportProgressDialog::tr("Export finished")));
    auto *form = progress->findChild<Audio::Internal::AudioExportView *>();
    QVERIFY(form && form->rootObject());
    auto *indicator = form->rootObject()->findChild<QQuickItem *>("audioExportProgress");
    QVERIFY(indicator);
    QCOMPARE(indicator->property("value").toReal(), 100.0);
    QCOMPARE(indicator->property("taskStatus").toInt(),
             clipping ? TaskGlobal::Warning : TaskGlobal::Normal);
    auto *warnings = form->rootObject()->findChild<QQuickItem *>("audioExportWarnings");
    QVERIFY(warnings);
    if (clipping) {
        QVERIFY(warnings->property("count").toInt() > 0);
        const auto message =
            separated ? AudioExportProgressDialog::tr("Clipping is detected in track %L1 \"%2\"")
                            .arg(2)
                            .arg(track.name)
                      : AudioExportProgressDialog::tr("Clipping is detected");
        QVERIFY(progress->warnings().contains(message));
        auto *toggle = form->rootObject()->findChild<QQuickItem *>("audioExportWarningsToggle");
        QVERIFY(toggle);
        QVERIFY(!warnings->isVisible());
        QTest::mouseClick(form, Qt::LeftButton, Qt::NoModifier, TestSupport::quickCenter(toggle));
        QTRY_VERIFY(warnings->isVisible());
        QVERIFY(!progress->grab().isNull());
        QTest::mouseClick(form, Qt::LeftButton, Qt::NoModifier, TestSupport::quickCenter(toggle));
        QVERIFY(!warnings->isVisible());
    } else {
        QCOMPARE(warnings->property("count").toInt(), 0);
    }
    auto *close = exportButton(progress, AudioExportProgressDialog::tr("Close"));
    auto *cancel = exportButton(progress, AudioExportProgressDialog::tr("Cancel"));
    QVERIFY(close && close->isVisible() && close->isEnabled());
    QVERIFY(cancel && !cancel->isVisible() && !cancel->isEnabled());
    QVERIFY(QFileInfo(outputPath).isFile());
    QVERIFY(QFileInfo(outputPath).size() > 44);
    verifyTaskCleanup(Automation::AutomationTaskState::Succeeded);
    if (closeWindow)
        progress->close();
    else
        clickFooter(close);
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
