pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

ThemedTextField {
    id: field
    required property string formattedValue
    required property var commitValue
    required property int stepModifier
    property bool popup: false
    property Item nextFocusItem: null
    property bool dirty: false
    signal stepped(int steps)
    signal confirmed()
    leftPadding: 11
    rightPadding: 54
    implicitWidth: Math.ceil(metrics.advanceWidth(formattedValue)) + leftPadding + rightPadding + 1
    verticalAlignment: popup ? TextInput.AlignTop : TextInput.AlignVCenter
    topPadding: popup ? Math.floor((height - Math.round(metrics.height) + 1) / 2) : 0
    FontMetrics { id: metrics; font: field.font }
    color: readout.visible ? "transparent" : colors["control.foreground.default"]
    ScreenLabel {
        id: readout
        x: field.leftPadding
        y: field.baselineOffset - metrics.ascent
        width: Math.max(0, field.width - field.leftPadding - field.rightPadding)
        height: Math.max(Math.round(metrics.height), Math.ceil(metrics.boundingRect(text).height))
        visible: !field.activeFocus && !field.selectedText.length && !field.preeditText.length
        text: field.displayText
        font: field.font
        color: field.colors["control.foreground.default"]
        backgroundColor: Qt.tint(field.underlyingColor, field.surface)
        originRoot: field.originRoot
        rootOrigin: field.rootOrigin
    }
    function finish(): bool {
        if (!dirty) return true
        const ok = commitValue(text)
        dirty = false
        return ok
    }
    function discard() { dirty = false }
    function step(amount) {
        finish()
        stepped(amount)
    }
    Binding on text {
        when: !field.dirty
        value: field.formattedValue
        restoreMode: Binding.RestoreNone
    }
    onTextEdited: dirty = true
    onActiveFocusChanged: {
        if (!activeFocus) finish()
        else if (focusReason === Qt.TabFocusReason || focusReason === Qt.BacktabFocusReason) selectAll()
    }
    onAccepted: if (finish()) confirmed()
    Keys.onTabPressed: function(event) {
        finish()
        if (nextFocusItem) nextFocusItem.forceActiveFocus(Qt.TabFocusReason)
        else event.accepted = false
    }
    Keys.onUpPressed: event => step(event.modifiers & stepModifier ? 10 : 1)
    Keys.onDownPressed: event => step(event.modifiers & stepModifier ? -10 : -1)
    Accessible.role: Accessible.SpinBox
    Accessible.onIncreaseAction: step(1)
    Accessible.onDecreaseAction: step(-1)
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
            step(event.key === Qt.Key_PageUp ? 10 : -10)
            event.accepted = true
        } else if (event.key === Qt.Key_Menu) {
            contextMenu.popup()
            event.accepted = true
        }
    }
    component Arrow: Basic.Button {
        id: arrow
        required property bool up
        objectName: field.objectName + (up ? "Up" : "Down")
        width: 24; height: 22
        anchors.verticalCenter: parent.verticalCenter
        hoverEnabled: true; autoRepeat: true
        focusPolicy: Qt.NoFocus
        Accessible.name: up ? qsTranslate("SVS::ExpressionSpinBox", "Step Up") : qsTranslate("SVS::ExpressionSpinBox", "Step Down")
        onClicked: field.step(up ? 1 : -1)
        contentItem: ScreenPixmapIcon {
            originRoot: field.originRoot
            rootOrigin: field.rootOrigin
            glyph: arrow.up ? "chevron_up_16_regular" : "chevron_down_16_regular"
            tint: field.colors["control.foreground.default"]
            nativeSvg: true
        }
        background: ScreenControlShape {
            fill: arrow.pressed ? field.colors["control.fill.pressed"] :
                  arrow.hovered ? field.colors["control.fill.hover"] : "transparent"
            radius: 4
            originRoot: field.originRoot; rootOrigin: field.rootOrigin
        }
    }
    Arrow { up: true; anchors.right: parent.right; anchors.rightMargin: 28 }
    Arrow { up: false; anchors.right: parent.right; anchors.rightMargin: 4 }
    WheelHandler {
        property int remainder: 0
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: function(event) {
            const horizontalWheel = Qt.platform.os === "osx" && (event.modifiers & Qt.ShiftModifier) && !event.angleDelta.y
            remainder += horizontalWheel ? event.angleDelta.x : event.angleDelta.y
            const steps = Math.trunc(remainder / 120)
            remainder -= steps * 120
            if (steps) field.step(event.modifiers & field.stepModifier ? 10 * steps : steps)
            event.accepted = true
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: function(point) { contextMenu.popup(field, point.position) }
    }
    Basic.Menu {
        id: contextMenu
        popupType: Basic.Popup.Window
        font: field.font
        palette.window: field.colors["surface.popup"]
        palette.windowText: field.colors["text.primary"]
        palette.text: field.colors["text.primary"]
        palette.buttonText: field.colors["text.primary"]
        palette.highlight: field.colors["control.fill.hover"]
        palette.highlightedText: field.colors["text.primary"]
        background: Rectangle {
            color: field.colors["surface.popup"]
            radius: 6
            border.color: field.colors["control.border.default"]
        }
        Basic.MenuItem { text: qsTranslate("QLineEdit", "&Undo"); enabled: field.canUndo; onTriggered: field.undo() }
        Basic.MenuItem { text: qsTranslate("QLineEdit", "&Redo"); enabled: field.canRedo; onTriggered: field.redo() }
        Basic.MenuSeparator {}
        Basic.MenuItem { text: qsTranslate("QLineEdit", "Cu&t"); enabled: field.selectedText.length > 0; onTriggered: field.cut() }
        Basic.MenuItem { text: qsTranslate("QLineEdit", "&Copy"); enabled: field.selectedText.length > 0; onTriggered: field.copy() }
        Basic.MenuItem { text: qsTranslate("QLineEdit", "&Paste"); enabled: field.canPaste; onTriggered: field.paste() }
        Basic.MenuItem { text: qsTranslate("QLineEdit", "Delete"); enabled: field.selectedText.length > 0; onTriggered: field.remove(field.selectionStart, field.selectionEnd) }
        Basic.MenuItem { text: qsTranslate("QLineEdit", "Select All"); onTriggered: field.selectAll() }
        Basic.MenuSeparator {}
        Basic.MenuItem { text: qsTranslate("SVS::ExpressionSpinBox", "Step Up"); onTriggered: field.step(1) }
        Basic.MenuItem { text: qsTranslate("SVS::ExpressionSpinBox", "Step Down"); onTriggered: field.step(-1) }
    }
    function dismissMenu(): bool {
        if (!contextMenu.visible) return false
        contextMenu.close()
        return true
    }
}
