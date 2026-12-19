pragma ComponentBehavior: Bound
import QtQuick

ExportChoice {
    objectName: "audioExportMixing"
    model: [qsTranslate("Audio::Internal::AudioExportDialog", "Mixed"), qsTranslate("Audio::Internal::AudioExportDialog", "Separated"), qsTranslate("Audio::Internal::AudioExportDialog", "Separated (through master track)")]
    currentIndex: form.editor.mix.mixing
    onActivated: index => form.editor.setMixing(index)
}
