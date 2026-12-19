pragma ComponentBehavior: Bound
import QtQuick

ExportCard {
    id: card
    readonly property Item page: card.form
    title: qsTranslate("Audio::Internal::AudioExportDialog", "Output Format")
    ExportRow {
        form: card.page
        label: qsTranslate("Audio::Internal::AudioExportDialog", "&Format"); divider: false
        control: ExportChoice {
            form: card.page
            objectName: "audioExportFileType"
            model: [qsTranslate("Audio::Internal::AudioExportDialog", "WAV"), qsTranslate("Audio::Internal::AudioExportDialog", "FLAC"), qsTranslate("Audio::Internal::AudioExportDialog", "Ogg Vorbis"), qsTranslate("Audio::Internal::AudioExportDialog", "MP3")]
            currentIndex: card.page.editor.encoding.fileType
            onActivated: index => card.page.editor.setFileType(index)
        }
    }
    ExportRow {
        form: card.page
        label: qsTranslate("Audio::Internal::AudioExportDialog", "&Sample rate")
        mnemonicTarget: sampleRate.editor
        control: ExportChoice {
            form: card.page
            id: sampleRate
            objectName: "audioExportSampleRate"; acceptsText: true
            model: card.page.editor.sampleRates
            currentIndex: model.indexOf(card.page.editor.encoding.sampleRate)
            inputText: card.page.editor.encoding.sampleRate
            inputValidator: DoubleValidator { bottom: 0.01; decimals: 2 }
            onTextCommitted: (text, finished) => { if (!finished) card.page.editor.setSampleRate(text) }
            onActivated: index => card.page.editor.setSampleRate(model[index])
        }
    }
    ExportRow {
        form: card.page
        label: qsTranslate("Audio::Internal::AudioExportDialog", "C&hannel")
        control: ExportChoice {
            form: card.page
            objectName: "audioExportChannel"
            model: [qsTranslate("Audio::Internal::AudioExportDialog", "Mono"), qsTranslate("Audio::Internal::AudioExportDialog", "Stereo")]
            currentIndex: card.page.editor.encoding.channel
            onActivated: index => card.page.editor.setChannel(index)
        }
    }
    ExportRow {
        form: card.page
        label: card.page.editor.encoding.encoderTitle
        mnemonicTarget: encoder.acceptsText ? encoder.editor : encoder
        control: ExportChoice {
            form: card.page
            id: encoder
            objectName: "audioExportFormatOption"
            model: card.page.editor.encoding.encoderChoices
            acceptsText: card.page.editor.encoding.editableQuality
            currentIndex: card.page.editor.encoding.encoderIndex
            inputText: card.page.editor.encoding.quality
            inputValidator: IntValidator { bottom: 0; top: 10 }
            onActivated: index => card.page.editor.setEncoderOption(index)
            onTextCommitted: (text, finished) => card.page.editor.setQuality(text, finished)
        }
    }
    ExportRow {
        form: card.page
        visible: card.page.editor.encoding.hasCompression
        label: qsTranslate("Audio::Internal::AudioExportDialog", "Compression &level")
        description: qsTranslate("Audio::Internal::AudioExportDialog", "Trades file size against encoding time. The decoded audio is unaffected.")
        control: ExportChoice {
            form: card.page
            objectName: "audioExportCompression"
            model: ["0","1","2","3","4","5","6","7","8"]
            currentIndex: card.page.editor.encoding.compression
            onActivated: index => card.page.editor.setCompression(index)
        }
    }
}
