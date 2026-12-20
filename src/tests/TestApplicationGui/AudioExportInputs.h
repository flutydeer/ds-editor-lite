#pragma once

#include "UI/Dialogs/Audio/AudioExportDialog.h"

namespace ExportInputs {
    using Audio::AudioExporter;
    using Audio::AudioExporterConfig;

    struct ExportControls {
        explicit ExportControls(AudioExportDialog &dialog);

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

    QQuickItem *exportItem(QuickFormDialog &dialog, const QString &name);
    QQuickItem *exportButton(QQuickWindow &dialog, const QString &text);
    void clickControl(QQuickItem *item, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void resetExportPreferences();
    void pasteText(QQuickItem *edit, const QString &text);
    QQuickItem *choiceEditor(QQuickItem *choice);
    bool chooseOption(QQuickItem *combo, int index);
    void inspectExportPlan(AudioExportDialog &dialog, const QStringList &expectedFiles,
                           AudioExporter::Warning expectedWarnings);
}
