#include "AudioExportInputs.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/Audio/AudioSettings.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QKeySequence>
#include <QPointer>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace ExportInputs {
    ExportControls::ExportControls(AudioExportDialog &dialog)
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

    QQuickItem *exportItem(QuickFormDialog &dialog, const QString &name) {
        return TestSupport::findQuickItem(
            dialog.formItem(), [&](QQuickItem *item) { return item->objectName() == name; });
    }

    QQuickItem *exportButton(QQuickWindow &dialog, const QString &text) {
        return TestSupport::findQuickItem(dialog.contentItem(), [&](QQuickItem *item) {
            return item->isVisible() && item->property("commandId").isValid() &&
                   item->property("text").toString() == text;
        });
    }

    void clickControl(QQuickItem *item, Qt::KeyboardModifiers modifiers) {
        QVERIFY(item);
        auto *window = item->window();
        QVERIFY(window);
        QTest::mouseClick(window, Qt::LeftButton, modifiers, TestSupport::quickCenter(item), 0);
    }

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
        return choice ? choice->property("editor").value<QQuickItem *>() : nullptr;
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
            QTRY_VERIFY(
                (entry = exportItem(*preview, QStringLiteral("audioExportPlanFile-%1").arg(i))));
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
                QTRY_VERIFY((entry = exportItem(
                                 *preview, QStringLiteral("audioExportPlanWarning-%1").arg(i))));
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
