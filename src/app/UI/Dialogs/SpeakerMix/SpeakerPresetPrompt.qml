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
    readonly property real dpr: Math.fround(Screen.devicePixelRatio)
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
        buttons.forceLayout()
        show()
        requestActivate()
        if (naming) { input.forceActiveFocus(); input.selectAll() }
        else affirmative.forceActiveFocus(Qt.OtherFocusReason)
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: prompt.active && !prompt.naming
        onActivated: { if (cancel.activeFocus) prompt.close(); else prompt.confirm() }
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
            x: Math.round(prompt.margin * prompt.dpr) / prompt.dpr
            y: Math.round(prompt.topMargin * prompt.dpr) / prompt.dpr
            width: prompt.metrics.iconSide; height: width
            source: prompt.naming ? "" : "image://speaker-prompt/question/" + Screen.devicePixelRatio
            smooth: false
            Accessible.ignored: true
        }
        Ui.ScreenLabel {
            id: messageLines
            x: prompt.labelLeft; y: prompt.topMargin
            width: parent.width - x - prompt.margin
            height: Math.round(fm.height) * prompt.message.split("\n").length
            text: prompt.message
            wrap: true
            font: prompt.controlFont
            color: prompt.colors["text.primary"]
            backgroundColor: prompt.color
            originRoot: contents; rootOrigin: Qt.point(0,0)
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
            cursorDelegate: Item {
                id: caret
                property bool lit: true
                Connections {
                    target: input
                    function onCursorPositionChanged() { caret.lit = true; blink.restart() }
                }
                Timer {
                    id: blink
                    interval: Math.max(1, Qt.styleHints.cursorFlashTime / 2)
                    running: input.activeFocus && Qt.styleHints.cursorFlashTime > 0
                    repeat: true
                    onTriggered: caret.lit = !caret.lit
                }
                Rectangle {
                    y: 1 / prompt.dpr; width: Math.max(1, Math.round(prompt.dpr)) / prompt.dpr; height: parent.height
                    visible: input.cursorVisible && input.selectionStart === input.selectionEnd && caret.lit
                    color: Qt.rgba(1-input.surface.r, 1-input.surface.g, 1-input.surface.b, 1)
                }
            }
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
                id: affirmative
                objectName: "mixPromptAccept"
                text: prompt.naming ? qsTranslate("QPlatformTheme", "OK") : qsTranslate("QPlatformTheme", "&Yes")
                onClicked: prompt.confirm()
                Keys.onReturnPressed: prompt.confirm()
                Keys.onEnterPressed: prompt.confirm()
            }
            Action {
                id: cancel
                objectName: "mixPromptCancel"
                text: prompt.naming ? qsTranslate("QPlatformTheme", "Cancel") : qsTranslate("QPlatformTheme", "&No")
                onClicked: prompt.close()
                Keys.onReturnPressed: prompt.close()
                Keys.onEnterPressed: prompt.close()
            }
        }
    }
}
