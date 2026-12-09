pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Options
import ".."
import "../options"

ExportForm {
    id: page
    objectName: "audioExportCards"
    required property QtObject editor
    readonly property var dataValues: editor.values
    readonly property point screenOrigin: rootOrigin
    implicitWidth: editor.advanced ? 1000 : 512
    implicitHeight: outer.implicitHeight
    minimumContentWidth: (formLoader.item ? formLoader.item.minimumWidth : 0) + 24
    minimumContentHeight: (warningCard.visible ? warningCard.height + 12 : 0)
                          + (keepOpen.visible ? keepOpen.height + 12 : 0) + 50
    function prepareForSizing() {
        formLoader.item?.prepareForSizing()
    }
    function labelFont(px) {
        return Qt.font({family: controlFont.family, pixelSize: px, weight: controlFont.weight,
                        italic: controlFont.italic})
    }
    function reveal(control) {
        const local = control.mapToItem(scroller.contentItem, 0, 0)
        if (local.x < scroller.contentX) scroller.contentX = Math.max(0, local.x - 6)
        else if (local.x + control.width > scroller.contentX + scroller.width)
            scroller.contentX = Math.min(Math.max(0, scroller.contentWidth - scroller.width),
                                         local.x + control.width - scroller.width + 6)
        if (local.y < scroller.contentY) scroller.contentY = Math.max(0, local.y - 6)
        else if (local.y + control.height > scroller.contentY + scroller.height)
            scroller.contentY = Math.min(Math.max(0, scroller.contentHeight - scroller.height),
                                         local.y + control.height - scroller.height + 6)
    }
    component Card: ExportCard { form: page }
    component Entry: ExportRow { form: page }
    component Choice: ExportChoice { form: page }
    component ActionButton: ThemedTextButton {
        originRoot: page; rootOrigin: page.rootOrigin; colors: page.colors; font: page.controlFont
        onActiveFocusChanged: if (activeFocus) page.reveal(this)
    }
    component Field: ThemedTextField {
        originRoot: page; rootOrigin: page.rootOrigin; colors: page.colors; font: page.controlFont
        onActiveFocusChanged: if (activeFocus) page.reveal(this)
    }
    component Tool: Basic.ToolButton {
        id: tool
        required property string glyph
        property string hint
        implicitWidth: 24; implicitHeight: 24
        padding: 4
        Accessible.name: hint
        contentItem: ScreenPixmapIcon {
            glyph: tool.glyph; originRoot: page; rootOrigin: page.rootOrigin
            tint: page.colors["icon.primary"]; nativeSvg: true
        }
        background: ScreenControlShape {
            originRoot: page; rootOrigin: page.rootOrigin
            fill: tool.down ? page.colors["control.fill.pressed"]
                  : tool.hovered ? page.colors["control.fill.hover"] : "transparent"
        }
        HoverToolTip { colors: page.colors; text: tool.hint; pressed: tool.down }
    }
    component Mixing: Choice {
        objectName: "audioExportMixing"
        model: [qsTranslate("Audio::Internal::AudioExportDialog", "Mixed"), qsTranslate("Audio::Internal::AudioExportDialog", "Separated"), qsTranslate("Audio::Internal::AudioExportDialog", "Separated (through master track)")]
        currentIndex: page.dataValues.mixing
        onActivated: index => page.editor.setMixing(index)
    }
    component FormatCard: Card {
        title: qsTranslate("Audio::Internal::AudioExportDialog", "Output Format")
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "&Format"); divider: false
            control: Choice {
                objectName: "audioExportFileType"
                model: [qsTranslate("Audio::Internal::AudioExportDialog", "WAV"), qsTranslate("Audio::Internal::AudioExportDialog", "FLAC"), qsTranslate("Audio::Internal::AudioExportDialog", "Ogg Vorbis"), qsTranslate("Audio::Internal::AudioExportDialog", "MP3")]
                currentIndex: page.dataValues.fileType
                onActivated: index => page.editor.setFileType(index)
            }
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "&Sample rate")
            mnemonicTarget: sampleRate.editor
            control: Choice {
                id: sampleRate
                objectName: "audioExportSampleRate"; acceptsText: true
                model: page.editor.sampleRates
                currentIndex: model.indexOf(page.dataValues.sampleRate)
                inputText: page.dataValues.sampleRate
                inputValidator: DoubleValidator { bottom: 0.01; decimals: 2 }
                onTextCommitted: (text, finished) => { if (!finished) page.editor.setSampleRate(text) }
                onActivated: index => page.editor.setSampleRate(model[index])
            }
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "C&hannel")
            control: Choice {
                objectName: "audioExportChannel"
                model: [qsTranslate("Audio::Internal::AudioExportDialog", "Mono"), qsTranslate("Audio::Internal::AudioExportDialog", "Stereo")]
                currentIndex: page.dataValues.channel
                onActivated: index => page.editor.setChannel(index)
            }
        }
        Entry {
            label: page.dataValues.encoderTitle
            mnemonicTarget: encoder.acceptsText ? encoder.editor : encoder
            control: Choice {
                id: encoder
                objectName: "audioExportFormatOption"
                model: page.dataValues.encoderChoices
                acceptsText: page.dataValues.fileType === 2
                currentIndex: page.dataValues.encoderIndex
                inputText: page.dataValues.quality
                inputValidator: IntValidator { bottom: 0; top: 10 }
                onActivated: index => page.editor.setEncoderOption(index)
                onTextCommitted: (text, finished) => page.editor.setQuality(text, finished)
            }
        }
        Entry {
            visible: page.dataValues.fileType === 1
            label: qsTranslate("Audio::Internal::AudioExportDialog", "Compression &level")
            description: qsTranslate("Audio::Internal::AudioExportDialog", "Trades file size against encoding time. The decoded audio is unaffected.")
            control: Choice {
                objectName: "audioExportCompression"
                model: ["0","1","2","3","4","5","6","7","8"]
                currentIndex: page.dataValues.compression
                onActivated: index => page.editor.setCompression(index)
            }
        }
    }
    component OutputCard: Card {
        title: qsTranslate("Audio::Internal::AudioExportDialog", "Output File")
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "File &name"); divider: false; expand: true
            gap: page.editor.advanced ? 40 : 0
            mnemonicTarget: name
            control: Item {
                id: nameArea
                implicitWidth: page.editor.advanced ? 118 : 72
                implicitHeight: name.height
                Field {
                    id: name
                    objectName: "audioExportFileName"
                    y: 0
                    x: page.editor.advanced ? 0 : 6 + Math.max(40, Math.floor((parent.width - 6) / 2))
                    width: Math.max(0, parent.width - x - (tools.visible ? tools.width + 6 : 0))
                    height: 28; rightPadding: 8 + suffix.implicitWidth
                    placeholderText: page.editor.projectName
                    text: page.dataValues.fileName
                    onTextEdited: {
                        const position = cursorPosition, original = text
                        page.editor.setFileName(original)
                        if (text !== original) cursorPosition = Math.max(0, position - original.length + text.length)
                    }
                    ScreenLabel {
                        id: suffix; objectName: "audioExportFileNameSuffix"
                        anchors.right: parent.right; anchors.rightMargin: 8
                        width: implicitWidth; height: parent.height
                        text: page.dataValues.suffix; font: page.labelFont(13)
                        color: page.colors["text.secondary"]
                        backgroundColor: Qt.tint(page.colors["surface.panel"], name.surface)
                        originRoot: page; rootOrigin: page.rootOrigin
                    }
                }
                Row {
                    id: tools; visible: page.editor.advanced
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Tool {
                        id: tags; objectName: "audioExportTemplateButton"; glyph: "chevron_down_16_regular"
                        hint: qsTranslate("Audio::Internal::AudioExportDialog", "Insert a template tag")
                        onClicked: tagMenu.popup(tags, PopupWindowStyle.below(tags, Qt.size(tagMenu.width, tagMenu.height)))
                        Basic.Menu {
                            id: tagMenu
                            popupType: Basic.Popup.Window
                            font: page.controlFont
                            padding: 6
                            background: PopupSurface {
                                popup: tagMenu
                                color: page.colors["surface.popup"]
                                outline: page.colors["control.border.default"]
                            }
                            Repeater {
                                model: ["${projectName}","${sampleRate}","${today}","${trackName}","${trackIndex}"]
                                delegate: QuickMenuChoice {
                                    required property string modelData
                                    colors: page.colors
                                    menuFont: tagMenu.font
                                    text: modelData
                                    onTriggered: {
                                        const at = Math.min(name.selectionStart, name.selectionEnd)
                                        if (name.selectedText.length) name.remove(name.selectionStart, name.selectionEnd)
                                        name.insert(at, modelData)
                                        page.editor.setFileName(name.text)
                                        name.forceActiveFocus(Qt.PopupFocusReason)
                                    }
                                }
                            }
                        }
                    }
                    Tool {
                        objectName: "audioExportTemplateHelpButton"; glyph: "question_circle_16_regular"
                        hint: qsTranslate("Audio::Internal::AudioExportDialog", "<p>Template tags in the file name are replaced with the corresponding text:</p><ul><li><b>${projectName}</b>: the base name of the project file</li><li><b>${sampleRate}</b>: the sample rate of the export configuration</li><li><b>${today}</b>: today's date in \"yyyyMMdd\" format</li><li><b>${$}</b>: a single \"$\" character</li></ul><p>When the mixing option is not \"mixed\", the following tags are available as well:</p><ul><li><b>${trackName}</b>: the name of the track</li><li><b>${trackIndex}</b>: the index of the track (starting from 1)</li></ul><p>The file extension follows the format and the track tags are appended automatically unless the name already contains them.</p>")
                    }
                }
            }
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "Save &to"); expand: true
            mnemonicTarget: path
            control: Item {
                implicitWidth: browse.implicitWidth + 36; implicitHeight: 28
                Field {
                    id: path; objectName: "audioExportDirectory"
                    anchors.left: parent.left; anchors.right: browse.left; anchors.rightMargin: 6
                    height: parent.height; placeholderText: page.editor.projectDirectory
                    text: page.dataValues.directory
                    onTextEdited: page.editor.setDirectory(text)
                }
                ActionButton {
                    id: browse; objectName: "audioExportBrowse"; anchors.right: parent.right
                    text: qsTranslate("Audio::Internal::AudioExportDialog", "&Browse..."); onClicked: page.editor.browseFile()
                }
            }
        }
        Entry {
            visible: !page.editor.advanced
            label: qsTranslate("Audio::Internal::AudioExportDialog", "&Mixing option")
            control: Mixing {}
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "Preview"); expand: true
            control: Item {
                id: preview; objectName: "audioExportFileNamePreview"
                readonly property string text: page.dataValues.preview
                implicitWidth: 0; implicitHeight: previewLabel.implicitHeight
                clip: true
                ScreenLabel {
                    id: previewLabel; anchors.fill: parent; visible: !selection.activeFocus && !selectionMenu.visible
                    text: preview.text; font: page.labelFont(12)
                    horizontalAlignment: implicitWidth > width ? Qt.AlignLeft : Qt.AlignRight
                    elide: Qt.ElideNone; clipGlyphs: true
                    color: page.colors["text.secondary"]; backgroundColor: page.colors["surface.panel"]
                    originRoot: page; rootOrigin: page.rootOrigin
                }
                TextInput {
                    id: selection
                    objectName: "audioExportFileNamePreviewSelection"
                    anchors.fill: parent; readOnly: true; selectByMouse: true
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) page.reveal(this)
                    text: preview.text; font: page.labelFont(12)
                    horizontalAlignment: contentWidth > width ? TextInput.AlignLeft : TextInput.AlignRight
                    verticalAlignment: TextInput.AlignVCenter; renderType: Text.NativeRendering
                    color: activeFocus || selectionMenu.visible ? page.colors["text.secondary"] : "transparent"
                    selectionColor: page.colors["selection.textFill"]
                    selectedTextColor: page.colors["selection.text"]
                    TextEditContext { id: selectionMenu; editor: selection }
                }
                ScreenToolTip {
                    parent: preview; colors: page.colors; pointerPosition: previewHover.point.position
                    text: preview.text; visible: previewHover.hovered && text.length > 0
                }
                HoverHandler { id: previewHover }
            }
        }
    }

    component PresetCard: Card {
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "&Preset")
            divider: false
            mnemonicTarget: presets
            control: Row {
                spacing: 6
                Choice {
                    id: presets
                    objectName: "audioExportPreset"
                    model: page.dataValues.presetNames
                    currentIndex: page.dataValues.presetIndex
                    implicitWidth: Math.max(180, page.editor.choiceWidth(model, false, font))
                    onActivated: index => page.editor.selectPreset(index)
                }
                ActionButton {
                    objectName: "audioExportSavePreset"
                    text: qsTranslate("Audio::Internal::AudioExportDialog", "Save &As...")
                    onClicked: page.editor.savePreset()
                }
                ActionButton {
                    objectName: "audioExportDeletePreset"
                    text: qsTranslate("Audio::Internal::AudioExportDialog", "&Delete")
                    enabled: page.dataValues.customPreset
                    onClicked: page.editor.deletePreset()
                }
            }
        }
    }
    component MixerCard: Card {
        title: qsTranslate("Audio::Internal::AudioExportDialog", "Mixing")
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "&Mixing option")
            divider: false
            control: Mixing {}
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "Enable m&ute/solo")
            onMnemonicActivated: muteSolo.click()
            control: Basic.Switch {
                id: muteSolo
                objectName: "audioExportMuteSolo"
                implicitWidth: 40; implicitHeight: 28
                padding: 0
                hoverEnabled: true
                checked: page.dataValues.muteSolo
                Accessible.name: qsTranslate("Audio::Internal::AudioExportDialog", "Enable m&ute/solo").replace("&", "")
                onClicked: page.editor.setMuteSolo(checked)
                onActiveFocusChanged: if (activeFocus) page.reveal(this)
                indicator: SettingsStroke {
                    width: 40; height: 28
                    form: page; kind: SettingsControlStroke.Switch
                    inactive: page.colors["switch.trackOff"]
                    active: page.colors["switch.trackOn"]
                    thumb: page.colors["switch.thumbOff"]
                    thumbOn: page.colors["switch.thumbOn"]
                    position: muteSolo.visualPosition
                    thumbScale: muteSolo.pressed ? 0.85 : muteSolo.hovered ? 1.25 : 1
                    Behavior on position {
                        NumberAnimation { duration: Math.round(1.6 * page.motionDuration); easing.type: Easing.OutBack }
                    }
                    Behavior on thumbScale {
                        NumberAnimation { duration: Math.round(0.8 * page.motionDuration); easing.type: Easing.OutCubic }
                    }
                    Rectangle {
                        anchors.fill: parent; anchors.margins: 2
                        color: "transparent"; border.width: 1; radius: 6
                        border.color: page.colors["control.border.focus"]
                        visible: muteSolo.visualFocus
                    }
                }
                contentItem: null
                background: null
            }
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "&Source")
            control: Choice {
                objectName: "audioExportSource"
                model: [qsTranslate("Audio::Internal::AudioExportDialog", "All tracks"), qsTranslate("Audio::Internal::AudioExportDialog", "Selected tracks"), qsTranslate("Audio::Internal::AudioExportDialog", "Custom")]
                excludedIndex: 1
                currentIndex: page.dataValues.source
                onActivated: index => page.editor.setSourceOption(index)
            }
        }
        Entry { label: qsTranslate("Audio::Internal::AudioExportDialog", "Tracks"); control: Item {} }
        ExportTrackList { form: page }
    }

    Component {
        id: simplePage
        Column {
            function prepareForSizing() {
                format.prepareForSizing()
                output.prepareForSizing()
                forceLayout()
            }
            spacing: 12
            readonly property real minimumWidth: Math.max(format.minimumWidth, output.minimumWidth,
                                                          advancedLink.implicitWidth)
            FormatCard { id: format; width: parent.width }
            OutputCard { id: output; width: parent.width }
            Basic.Button {
                id: advancedLink
                objectName: "audioExportAdvancedLink"
                text: qsTranslate("Audio::Internal::AudioExportDialog", "Advanced export...")
                font: page.controlFont
                padding: 0
                horizontalPadding: 0
                implicitHeight: Math.max(26, linkText.implicitHeight)
                background: null
                contentItem: ScreenLabel {
                    id: linkText
                    text: advancedLink.text; font: advancedLink.font
                    color: page.colors[advancedLink.hovered ? "accent.hover" : "text.accent"]
                    originRoot: page; rootOrigin: page.rootOrigin
                    backgroundColor: page.colors["surface.window"]
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                onActiveFocusChanged: if (activeFocus) page.reveal(this)
                onClicked: page.editor.openAdvancedDialog()
            }
        }
    }
    Component {
        id: advancedPage
        Column {
            id: advanced
            function prepareForSizing() {
                preset.prepareForSizing()
                mixer.prepareForSizing()
                format.prepareForSizing()
                output.prepareForSizing()
                forceLayout()
            }
            spacing: 12
            readonly property real rightMinimum: Math.max(format.minimumWidth, output.minimumWidth)
            readonly property real minimumWidth: Math.max(preset.minimumWidth,
                mixer.minimumWidth + rightMinimum + spacing)
            PresetCard { id: preset; width: parent.width }
            Item {
                id: columns
                width: parent.width; height: Math.max(mixer.height, output.y + output.height)
                readonly property real usableWidth: width - advanced.spacing
                MixerCard {
                    id: mixer
                    width: Math.max(minimumWidth, Math.min(Math.ceil(columns.usableWidth / 2),
                                                          columns.usableWidth - advanced.rightMinimum))
                }
                FormatCard { id: format; x: mixer.width + advanced.spacing; width: parent.width - x }
                OutputCard { id: output; x: format.x; width: format.width; y: format.height + 12 }
            }
        }
    }
    Item {
        id: outer
        anchors.fill: parent
        readonly property real fixedHeight: (keepOpen.visible ? keepOpen.height + 12 : 0)
                                            + (warningCard.visible ? warningCard.height + 12 : 0)
        implicitHeight: scroller.contentHeight + fixedHeight
        Flickable {
            id: scroller
            width: parent.width; height: Math.max(0, parent.height - outer.fixedHeight)
            contentWidth: Math.max(width, page.minimumContentWidth)
            contentHeight: formLoader.height + 12
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.AutoFlickIfNeeded
            clip: true
            Loader {
                id: formLoader
                x: 12; width: Math.max(0, scroller.contentWidth - 24)
                sourceComponent: page.editor.advanced ? advancedPage : simplePage
            }
            ViewportOverlayBar {
                viewport: scroller
                menuColors: page.colors
                originRoot: page
                rootOrigin: page.rootOrigin
            }
        }
        DialogCheckBox {
            id: keepOpen
            objectName: "audioExportKeepOpen"
            x: 12; y: scroller.height + 12
            visible: page.editor.advanced
            mnemonicText: qsTranslate("Audio::Internal::AudioExportDialog", "&Keep this dialog open after successful export")
            font: page.controlFont
            originRoot: page; rootOrigin: page.rootOrigin; colors: page.colors
            underlyingColor: page.colors["surface.window"]
            checked: page.editor.keepOpen
            onClicked: page.editor.keepOpen = checked
            Shortcut {
                sequence: page.editor.mnemonic(keepOpen.mnemonicText)
                enabled: keepOpen.visible && keepOpen.enabled
                onActivated: keepOpen.click()
            }
        }
        Item {
            id: warningCard
            objectName: "audioExportWarningCard"
            x: 12; anchors.bottom: parent.bottom
            width: Math.max(0, parent.width - 24)
            height: Math.max(16, warningText.implicitHeight) + 20
            visible: page.dataValues.warnings.length > 0
            ScreenControlShape {
                anchors.fill: parent
                radius: 8
                fill: page.colors["status.warning.surface"]
                stroke: page.colors["status.warning.border"]
                originRoot: page; rootOrigin: page.rootOrigin
            }
            ScreenPixmapIcon {
                x: 12; y: 10; width: 16; height: 16
                originRoot: page; rootOrigin: page.rootOrigin
                glyph: "warning_16_filled"; tint: page.colors["status.warning"]; nativeSvg: true
            }
            ScreenLabel {
                id: warningText
                objectName: "audioExportWarningText"
                x: 36; y: 10; width: Math.max(0, parent.width - x - 12)
                height: implicitHeight
                text: page.dataValues.warnings; font: page.controlFont
                wrap: true; elide: Qt.ElideNone
                color: page.colors["status.warning.text"]
                backgroundColor: Qt.tint(page.colors["surface.window"], page.colors["status.warning.surface"])
                originRoot: page; rootOrigin: page.rootOrigin
            }
        }
    }
}
