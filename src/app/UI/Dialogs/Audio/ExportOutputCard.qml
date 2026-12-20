pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import ".."

ExportCard {
    id: card
    readonly property Item page: card.form
    component Field: ThemedTextField {
        font: card.page.controlFont
        onActiveFocusChanged: if (activeFocus) card.page.reveal(this)
    }
    component Tool: Basic.ToolButton {
        id: tool
        required property string glyph
        property string hint
        property int hintFormat: Text.PlainText
        implicitWidth: UiMetrics.compactHeight; implicitHeight: UiMetrics.compactHeight
        padding: 4
        Accessible.name: hint
        contentItem: EditorIcon {
            glyph: tool.glyph
            tint: Theme.iconPrimary
        }
        background: ControlSurface {
            fill: tool.down ? Theme.controlFillPressed
                  : tool.hovered ? Theme.controlFillHover : "transparent"
        }
        HoverToolTip { text: tool.hint; textFormat: tool.hintFormat; pressed: tool.down }
    }
    title: qsTranslate("Audio::Internal::AudioExportDialog", "Output File")
    ExportRow {
        form: card.page
        label: qsTranslate("Audio::Internal::AudioExportDialog", "File &name"); divider: false; expand: true
        gap: card.page.editor.advanced ? 40 : 0
        mnemonicTarget: name
        control: Item {
            id: nameArea
            implicitWidth: card.page.editor.advanced ? 118 : 72
            implicitHeight: name.height
            Field {
                id: name
                objectName: "audioExportFileName"
                y: 0
                x: card.page.editor.advanced ? 0 : 6 + Math.max(40, Math.floor((parent.width - 6) / 2))
                width: Math.max(0, parent.width - x - (tools.visible ? tools.width + 6 : 0))
                height: UiMetrics.controlHeight; rightPadding: 8 + suffix.implicitWidth
                placeholderText: card.page.editor.projectName
                text: card.page.editor.fileName
                onTextEdited: {
                    const position = cursorPosition, original = text
                    card.page.editor.setFileName(original)
                    if (text !== original) cursorPosition = Math.max(0, position - original.length + text.length)
                }
                ThemedLabel {
                    id: suffix; objectName: "audioExportFileNameSuffix"
                    anchors.right: parent.right; anchors.rightMargin: 8
                    width: implicitWidth; height: parent.height
                    text: card.page.editor.encoding.suffix; font: card.page.labelFont(UiMetrics.labelPixels)
                    color: Theme.textSecondary
                }
            }
            Row {
                id: tools; visible: card.page.editor.advanced
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: UiMetrics.controlSpacing
                Tool {
                    id: tags; objectName: "audioExportTemplateButton"; glyph: "chevron_down_16_regular"
                    hint: qsTranslate("Audio::Internal::AudioExportDialog", "Insert a template tag")
                    onClicked: tagMenu.openBelow(tags)
                    ThemedMenu {
                        id: tagMenu
                        font: card.page.controlFont
                        Repeater {
                            model: ["${projectName}","${sampleRate}","${today}","${trackName}","${trackIndex}"]
                            delegate: QuickMenuChoice {
                                required property string modelData
                                menuFont: tagMenu.font
                                text: modelData
                                onTriggered: {
                                    const at = Math.min(name.selectionStart, name.selectionEnd)
                                    if (name.selectedText.length) name.remove(name.selectionStart, name.selectionEnd)
                                    name.insert(at, modelData)
                                    card.page.editor.setFileName(name.text)
                                    name.forceActiveFocus(Qt.PopupFocusReason)
                                }
                            }
                        }
                    }
                }
                Tool {
                    objectName: "audioExportTemplateHelpButton"; glyph: "question_circle_16_regular"
                    hintFormat: Text.RichText
                    hint: qsTranslate("Audio::Internal::AudioExportDialog", "<p>Template tags in the file name are replaced with the corresponding text:</p><ul><li><b>${projectName}</b>: the base name of the project file</li><li><b>${sampleRate}</b>: the sample rate of the export configuration</li><li><b>${today}</b>: today's date in \"yyyyMMdd\" format</li><li><b>${$}</b>: a single \"$\" character</li></ul><p>When the mixing option is not \"mixed\", the following tags are available as well:</p><ul><li><b>${trackName}</b>: the name of the track</li><li><b>${trackIndex}</b>: the index of the track (starting from 1)</li></ul><p>The file extension follows the format and the track tags are appended automatically unless the name already contains them.</p>")
                }
            }
        }
    }
    ExportRow {
        form: card.page
        label: qsTranslate("Audio::Internal::AudioExportDialog", "Save &to"); expand: true
        mnemonicTarget: path
        control: Item {
            implicitWidth: browse.implicitWidth + 36; implicitHeight: UiMetrics.controlHeight
            Field {
                id: path; objectName: "audioExportDirectory"
                anchors.left: parent.left; anchors.right: browse.left; anchors.rightMargin: 6
                height: parent.height; placeholderText: card.page.editor.projectDirectory
                text: card.page.editor.directory
                onTextEdited: card.page.editor.setDirectory(text)
            }
            ThemedTextButton {
                font: card.page.controlFont
                onActiveFocusChanged: if (activeFocus) card.page.reveal(this)
                id: browse; objectName: "audioExportBrowse"; anchors.right: parent.right
                text: qsTranslate("Audio::Internal::AudioExportDialog", "&Browse..."); onClicked: card.page.editor.browseFile()
            }
        }
    }
    ExportRow {
        form: card.page
        visible: !card.page.editor.advanced
        label: qsTranslate("Audio::Internal::AudioExportDialog", "&Mixing option")
        control: ExportMixingChoice { form: card.page }
    }
    ExportRow {
        form: card.page
        label: qsTranslate("Audio::Internal::AudioExportDialog", "Preview"); expand: true
        control: Item {
            id: preview; objectName: "audioExportFileNamePreview"
            readonly property string text: card.page.editor.preview
            implicitWidth: 0; implicitHeight: selection.implicitHeight
            clip: true
            TextInput {
                id: selection
                objectName: "audioExportFileNamePreviewSelection"
                anchors.fill: parent; readOnly: true; selectByMouse: true
                activeFocusOnTab: true
                onActiveFocusChanged: if (activeFocus) card.page.reveal(this)
                text: preview.text; font: card.page.labelFont(UiMetrics.captionPixels)
                horizontalAlignment: contentWidth > width ? TextInput.AlignLeft : TextInput.AlignRight
                verticalAlignment: TextInput.AlignVCenter
                color: Theme.textSecondary
                selectionColor: Theme.selectionTextFill
                selectedTextColor: Theme.selectionText
                TextEditContext { editor: selection }
            }
            ScreenToolTip {
                parent: preview; pointerPosition: previewHover.point.position
                text: preview.text; visible: previewHover.hovered && text.length > 0
            }
            HoverHandler { id: previewHover }
        }
    }
}
