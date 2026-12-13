pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import ".."
import "qrc:/ui/ScreenGeometry.js" as Geometry

ExportForm {
    id: page
    objectName: "audioExportCards"
    required property QtObject editor
    readonly property point screenOrigin: rootOrigin
    readonly property int sectionGap: 12
    implicitWidth: Math.max(minimumContentWidth, editor.advanced ? 1000 : 512)
    implicitHeight: outer.implicitHeight
    minimumContentWidth: (formLoader.item?.minimumWidth ?? 0) + 2 * sectionGap
    minimumContentHeight: outer.fixedHeight + 50
    function labelFont(px) {
        return Qt.font({family: controlFont.family, pixelSize: px, weight: controlFont.weight,
                        italic: controlFont.italic})
    }
    function reveal(control) {
        Geometry.revealControl(scroller, control, 6, 0)
    }
    component Card: ExportCard { form: page }
    component Entry: ExportRow { form: page }
    component Choice: ExportChoice { form: page }
    component ActionButton: ThemedTextButton {
        originRoot: page; rootOrigin: page.rootOrigin; font: page.controlFont
        onActiveFocusChanged: if (activeFocus) page.reveal(this)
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
                    model: page.editor.presetNames
                    currentIndex: page.editor.presetIndex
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
                    enabled: page.editor.customPreset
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
            control: ExportMixingChoice { form: page }
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "Enable m&ute/solo")
            onMnemonicActivated: muteSolo.click()
            control: ThemedSwitch {
                id: muteSolo
                objectName: "audioExportMuteSolo"
                form: page
                animationScale: page.dialog.motionScale
                checked: page.editor.mix.muteSolo
                Accessible.name: qsTranslate("Audio::Internal::AudioExportDialog", "Enable m&ute/solo").replace("&", "")
                onClicked: page.editor.setMuteSolo(checked)
                onActiveFocusChanged: if (activeFocus) page.reveal(this)
            }
        }
        Entry {
            label: qsTranslate("Audio::Internal::AudioExportDialog", "&Source")
            control: Choice {
                objectName: "audioExportSource"
                model: [qsTranslate("Audio::Internal::AudioExportDialog", "All tracks"), qsTranslate("Audio::Internal::AudioExportDialog", "Selected tracks"), qsTranslate("Audio::Internal::AudioExportDialog", "Custom")]
                excludedIndex: page.editor.selectionOnlySource
                currentIndex: page.editor.mix.source
                onActivated: index => page.editor.setSourceOption(index)
            }
        }
        Entry { label: qsTranslate("Audio::Internal::AudioExportDialog", "Tracks"); control: Item {} }
        ExportTrackList { form: page }
    }

    Component {
        id: simplePage
        Item {
            implicitHeight: advancedLink.y + advancedLink.height
            readonly property real minimumWidth: Math.max(format.minimumWidth, output.minimumWidth,
                                                          advancedLink.implicitWidth)
            ExportFormatCard { form: page; id: format; width: parent.width }
            ExportOutputCard { form: page; id: output; width: parent.width; y: format.height + page.sectionGap }
            Basic.Button {
                id: advancedLink
                y: output.y + output.height + page.sectionGap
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
                    color: advancedLink.hovered ? Theme.accentHover : Theme.textAccent
                    originRoot: page; rootOrigin: page.rootOrigin
                    backgroundColor: Theme.surfaceWindow
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                onActiveFocusChanged: if (activeFocus) page.reveal(this)
                onClicked: page.editor.openAdvancedDialog()
            }
        }
    }
    Component {
        id: advancedPage
        Item {
            id: advanced
            implicitHeight: columns.y + columns.height
            readonly property real rightMinimum: Math.max(format.minimumWidth, output.minimumWidth)
            readonly property real minimumWidth: Math.max(preset.minimumWidth,
                mixer.minimumWidth + rightMinimum + page.sectionGap)
            PresetCard { id: preset; width: parent.width }
            Item {
                id: columns
                y: preset.height + page.sectionGap
                width: parent.width; height: Math.max(mixer.height, output.y + output.height)
                readonly property real usableWidth: width - page.sectionGap
                MixerCard {
                    id: mixer
                    width: Math.max(minimumWidth, Math.min(Math.ceil(columns.usableWidth / 2),
                                                          columns.usableWidth - advanced.rightMinimum))
                }
                ExportFormatCard { form: page; id: format; x: mixer.width + page.sectionGap; width: parent.width - x }
                ExportOutputCard { form: page; id: output; x: format.x; width: format.width; y: format.height + page.sectionGap }
            }
        }
    }
    Item {
        id: outer
        anchors.fill: parent
        readonly property real fixedHeight: (keepOpen.visible ? keepOpen.height + page.sectionGap : 0)
                                            + (warningCard.visible ? warningCard.height + page.sectionGap : 0)
        implicitHeight: scroller.contentHeight + fixedHeight
        Flickable {
            id: scroller
            width: parent.width; height: Math.max(0, parent.height - outer.fixedHeight)
            contentWidth: Math.max(width, page.minimumContentWidth)
            contentHeight: formLoader.height + page.sectionGap
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.AutoFlickIfNeeded
            clip: true
            Loader {
                id: formLoader
                x: page.sectionGap; width: Math.max(0, scroller.contentWidth - 2 * page.sectionGap)
                sourceComponent: page.editor.advanced ? advancedPage : simplePage
            }
            ViewportOverlayBar {
                viewport: scroller
                originRoot: page
                rootOrigin: page.rootOrigin
            }
        }
        DialogCheckBox {
            id: keepOpen
            objectName: "audioExportKeepOpen"
            x: page.sectionGap; y: scroller.height + page.sectionGap
            visible: page.editor.advanced
            mnemonicText: qsTranslate("Audio::Internal::AudioExportDialog", "&Keep this dialog open after successful export")
            font: page.controlFont
            originRoot: page; rootOrigin: page.rootOrigin
            underlyingColor: Theme.surfaceWindow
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
            x: page.sectionGap; anchors.bottom: parent.bottom
            width: Math.max(0, parent.width - 2 * page.sectionGap)
            height: Math.max(16, warningText.implicitHeight) + 20
            visible: page.editor.warnings.length > 0
            ScreenControlShape {
                anchors.fill: parent
                radius: 8
                fill: Theme.statusWarningSurface
                stroke: Theme.statusWarningBorder
                originRoot: page; rootOrigin: page.rootOrigin
            }
            ScreenPixmapIcon {
                x: 12; y: 10; width: 16; height: 16
                originRoot: page; rootOrigin: page.rootOrigin
                glyph: "warning_16_filled"; tint: Theme.statusWarning; nativeSvg: true
            }
            ScreenLabel {
                id: warningText
                objectName: "audioExportWarningText"
                x: 36; y: 10; width: Math.max(0, parent.width - x - 12)
                height: implicitHeight
                text: page.editor.warnings; font: page.controlFont
                wrap: true; elide: Qt.ElideNone
                color: Theme.statusWarningText
                backgroundColor: Qt.tint(Theme.surfaceWindow, Theme.statusWarningSurface)
                originRoot: page; rootOrigin: page.rootOrigin
            }
        }
    }
}
