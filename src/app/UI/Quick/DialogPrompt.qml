pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Ui

Window {
    id: prompt
    property string controlPrefix: "dialog"
    objectName: controlPrefix + "Prompt"
    readonly property font controlFont: ControlStyle.controlFont
    required property bool asksForText
    required property string message
    readonly property int iconSide: QuickIcons.dialogIconSize
    property string initialText
    required property QtObject session
    property bool initialFocusPending: false
    readonly property bool macQuestion: !asksForText && Qt.platform.os === "osx"
    readonly property int margin: macQuestion ? 24 : 11
    readonly property int topMargin: macQuestion ? 15 : margin
    readonly property int bottomMargin: macQuestion ? 20 : margin
    readonly property int spacing: macQuestion ? 8 : 6
    readonly property int labelLeft: asksForText ? margin : margin + prompt.iconSide + (macQuestion ? 14 : 7 + 2 * spacing)
    readonly property int naturalWidth: asksForText ? Math.max(200, margin * 2 + buttons.width,
                                                         margin * 2 + Math.ceil(lineWidth)) :
        Math.max(margin * 2 + buttons.width, labelLeft + margin + Math.ceil(lineWidth))
    readonly property real lineWidth: {
        let widest = 0
        for (const line of message.split("\n")) widest = Math.max(widest, fm.advanceWidth(line))
        return widest
    }
    FontMetrics { id: fm; font: prompt.controlFont }
    flags: (macQuestion ? Qt.Sheet : Qt.Dialog) | Qt.WindowTitleHint | Qt.WindowSystemMenuHint | Qt.WindowCloseButtonHint
    modality: Qt.WindowModal
    color: Theme.surfaceWindow
    minimumWidth: naturalWidth
    maximumWidth: asksForText ? 16777215 : naturalWidth
    minimumHeight: buttons.y + buttons.height + bottomMargin
    maximumHeight: minimumHeight
    width: naturalWidth
    height: minimumHeight

    ScreenRoot { anchors.fill: parent }
    Connections {
        target: prompt.session
        function onOpenRequested() { prompt.openForOwner() }
    }
    function openForOwner() {
        input.text = initialText
        initialFocusPending = true
        width = naturalWidth
        height = minimumHeight
        buttons.forceLayout()
        show()
        requestActivate()
        focusInitialControl()
    }
    onActiveChanged: focusInitialControl()
    function focusInitialControl() {
        if (!active || !initialFocusPending) return
        initialFocusPending = false
        if (asksForText) {
            input.forceActiveFocus(Qt.PopupFocusReason)
            input.selectAll()
        } else {
            affirmative.forceActiveFocus(Qt.PopupFocusReason)
        }
    }
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: prompt.active && !prompt.asksForText
        onActivated: { if (cancel.activeFocus) prompt.close(); else prompt.confirm() }
    }
    function confirm() {
        session.confirm(input.text)
        close()
    }
    Item {
        width: prompt.width
        height: prompt.height
        focus: true
        Keys.onEscapePressed: event => { prompt.close(); event.accepted = true }
        Image {
            visible: !prompt.asksForText
            x: prompt.margin
            y: prompt.topMargin
            width: prompt.iconSide; height: width
            source: prompt.asksForText ? "" : QuickIcons.questionIcon(Screen.devicePixelRatio)
            Accessible.ignored: true
        }
        Ui.ThemedLabel {
            id: messageLines
            x: prompt.labelLeft; y: prompt.topMargin
            width: parent.width - x - prompt.margin
            height: Math.round(fm.height) * prompt.message.split("\n").length
            text: prompt.message
            wrapMode: Text.WordWrap
            font: prompt.controlFont
            color: Theme.textPrimary
        }
        Ui.ThemedTextField {
            id: input
            objectName: prompt.controlPrefix + "PromptInput"
            x: prompt.margin; y: messageLines.y + messageLines.height + prompt.spacing
            width: parent.width - 2 * x
            visible: prompt.asksForText
            focus: prompt.asksForText
            font: prompt.controlFont
            Accessible.name: prompt.message
            onAccepted: prompt.confirm()
            Keys.onEscapePressed: event => { prompt.close(); event.accepted = true }
        }
        Row {
            id: buttons
            x: parent.width - prompt.margin - width
            y: prompt.asksForText ? input.y + input.height + prompt.spacing :
                prompt.topMargin + Math.max(prompt.iconSide, messageLines.height) + (prompt.macQuestion ? 14 : 3 * prompt.spacing + 3)
            spacing: prompt.spacing
            layoutDirection: DialogCommand.NativeLayout === DialogCommand.WinLayout
                             ? Qt.LeftToRight : Qt.RightToLeft
            component Action: Ui.ThemedTextButton {
                font: prompt.controlFont
            }
            Action {
                id: affirmative
                focus: !prompt.asksForText
                objectName: prompt.controlPrefix + "PromptAccept"
                text: prompt.asksForText ? qsTranslate("QPlatformTheme", "OK") : qsTranslate("QPlatformTheme", "&Yes")
                onClicked: prompt.confirm()
                Keys.onReturnPressed: prompt.confirm()
                Keys.onEnterPressed: prompt.confirm()
            }
            Action {
                id: cancel
                objectName: prompt.controlPrefix + "PromptCancel"
                text: prompt.asksForText ? qsTranslate("QPlatformTheme", "Cancel") : qsTranslate("QPlatformTheme", "&No")
                onClicked: prompt.close()
                Keys.onReturnPressed: prompt.close()
                Keys.onEnterPressed: prompt.close()
            }
        }
    }
}
