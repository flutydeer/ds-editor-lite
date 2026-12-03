pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

Window {
    id: prompt
    objectName: "mixPrompt"
    required property QtObject editor
    required property font controlFont
    required property string operation
    readonly property bool naming: operation === "save"
    readonly property bool macQuestion: !naming && Qt.platform.os === "osx"
    readonly property var colors: editor.mixColors
    readonly property var metrics: editor.promptLayout()
    readonly property int margin: macQuestion ? 24 : metrics.margin
    readonly property int topMargin: macQuestion ? 15 : metrics.margin
    readonly property int bottomMargin: macQuestion ? 20 : metrics.margin
    readonly property int spacing: macQuestion ? 8 : metrics.spacing
    readonly property int labelLeft: naming ? margin : margin + metrics.iconSide + (macQuestion ? 14 : 7 + 2 * spacing)
    readonly property int naturalWidth: naming ? Math.max(200, margin * 2 + buttons.width) :
        Math.max(margin * 2 + buttons.width, labelLeft + margin + Math.ceil(lineWidth))
    readonly property real lineWidth: {
        let widest = 0
        for (const line of message.split("\n")) widest = Math.max(widest, fm.advanceWidth(line))
        return widest
    }
    readonly property string message: naming ? qsTranslate("SpeakerMixDialog", "Preset name") :
        operation === "delete" ? qsTranslate("SpeakerMixDialog", "Delete this preset?") :
        qsTranslate("SpeakerMixDialog", "Reset to init preset?\nAll current mix settings will be lost.")
    FontMetrics { id: fm; font: prompt.controlFont }
    flags: (macQuestion ? Qt.Sheet : Qt.Dialog) | Qt.WindowTitleHint | Qt.WindowSystemMenuHint | Qt.WindowCloseButtonHint
    modality: Qt.WindowModal
    color: colors["surface.window"]
    minimumWidth: naturalWidth
    maximumWidth: naming ? 16777215 : naturalWidth
    minimumHeight: buttons.y + buttons.height + bottomMargin
    maximumHeight: minimumHeight
    width: naturalWidth
    height: minimumHeight

    function openForOwner() {
        input.text = editor.presetIndex > 0 ? editor.presetNames[editor.presetIndex] : ""
        width = naturalWidth
        height = minimumHeight
        messageLines.forceLayout()
        buttons.forceLayout()
        show()
        requestActivate()
        if (naming) { input.forceActiveFocus(); input.selectAll() }
        else cancel.forceActiveFocus()
    }
    function confirm() {
        if (naming) editor.savePreset(input.text)
        else if (operation === "delete") editor.deletePreset()
        else editor.initializePreset()
        close()
    }
    Item {
        id: contents
        width: prompt.width
        height: prompt.height
        focus: true
        Keys.onEscapePressed: event => { prompt.close(); event.accepted = true }
        Image {
            visible: !prompt.naming
            x: prompt.margin; y: prompt.topMargin
            width: prompt.metrics.iconSide; height: width
            source: visible && prompt.visible ? prompt.editor.questionIcon(Screen.devicePixelRatio) : ""
            smooth: false
            Accessible.ignored: true
        }
        Column {
            id: messageLines
            x: prompt.labelLeft; y: prompt.topMargin
            width: parent.width - x - prompt.margin
            Repeater {
                model: prompt.message.split("\n")
                Ui.ScreenLabel {
                    required property string modelData
                    width: messageLines.width
                    height: Math.round(fm.height)
                    text: modelData
                    font: prompt.controlFont
                    color: prompt.colors["text.primary"]
                    backgroundColor: prompt.color
                    originRoot: contents; rootOrigin: Qt.point(0,0)
                }
            }
        }
        Ui.ThemedTextField {
            id: input
            objectName: "mixPresetName"
            x: prompt.margin; y: messageLines.y + messageLines.height + prompt.spacing
            width: parent.width - 2 * x
            visible: prompt.naming
            colors: prompt.colors
            originRoot: contents; rootOrigin: Qt.point(0,0)
            underlyingColor: prompt.color
            font: prompt.controlFont
            Accessible.name: qsTranslate("SpeakerMixDialog", "Preset name")
            onAccepted: prompt.confirm()
            Keys.onEscapePressed: event => { prompt.close(); event.accepted = true }
        }
        Row {
            id: buttons
            x: parent.width - prompt.margin - width
            y: prompt.naming ? input.y + input.height + prompt.spacing :
                prompt.topMargin + Math.max(prompt.metrics.iconSide, messageLines.height) + (prompt.macQuestion ? 14 : 3 * prompt.spacing + 3)
            spacing: prompt.spacing
            layoutDirection: prompt.metrics.reverseButtons ? Qt.RightToLeft : Qt.LeftToRight
            component Action: Ui.ThemedTextButton {
                colors: prompt.colors
                originRoot: contents; rootOrigin: Qt.point(0,0)
                underlyingColor: prompt.color
                font: prompt.controlFont
            }
            Action {
                objectName: "mixPromptAccept"
                text: prompt.naming ? qsTranslate("QPlatformTheme", "OK") : qsTranslate("QPlatformTheme", "Yes")
                onClicked: prompt.confirm()
            }
            Action {
                id: cancel
                objectName: "mixPromptCancel"
                text: prompt.naming ? qsTranslate("QPlatformTheme", "Cancel") : qsTranslate("QPlatformTheme", "No")
                onClicked: prompt.close()
            }
        }
    }
}
