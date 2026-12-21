pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

ThemedTextField {
    id: field
    required property string formattedValue
    required property var commitValue
    property Item nextFocusItem: null
    property bool dirty: false
    // Keep rejected text visible so the user can correct it instead of reverting.
    property bool retainInvalidText: false
    signal stepped(int steps)
    signal confirmed()
    leftPadding: 11
    rightPadding: 54
    implicitWidth: Math.ceil(metrics.advanceWidth(formattedValue)) + leftPadding + rightPadding + 1
    verticalAlignment: TextInput.AlignVCenter
    FontMetrics { id: metrics; font: field.font }
    function finish(): bool {
        if (!dirty) return true
        const ok = commitValue(text)
        dirty = !ok && field.retainInvalidText
        return ok
    }
    function discard() { dirty = false }
    function step(amount) {
        if (finish())
            stepped(amount)
    }
    Binding on text {
        when: !field.dirty
        value: field.formattedValue
        restoreMode: Binding.RestoreNone
    }
    onTextEdited: dirty = true
    onActiveFocusChanged: {
        if (!activeFocus) {
            if (!editContext.ownsFocus())
                finish()
        } else if (focusReason === Qt.TabFocusReason || focusReason === Qt.BacktabFocusReason) {
            selectAll()
        }
    }
    onAccepted: if (finish()) confirmed()
    Keys.onTabPressed: function(event) {
        finish()
        if (nextFocusItem) nextFocusItem.forceActiveFocus(Qt.TabFocusReason)
        else event.accepted = false
    }
    Keys.onUpPressed: event => step(event.modifiers & Qt.ControlModifier ? 10 : 1)
    Keys.onDownPressed: event => step(event.modifiers & Qt.ControlModifier ? -10 : -1)
    Accessible.role: Accessible.SpinBox
    Accessible.onIncreaseAction: step(1)
    Accessible.onDecreaseAction: step(-1)
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
            step(event.key === Qt.Key_PageUp ? 10 : -10)
            event.accepted = true
        }
    }
    component Arrow: Basic.Button {
        id: arrow
        required property bool up
        objectName: field.objectName + (up ? "Up" : "Down")
        width: UiMetrics.compactHeight; height: 22
        anchors.verticalCenter: parent.verticalCenter
        hoverEnabled: true; autoRepeat: true
        focusPolicy: Qt.NoFocus
        Accessible.name: up ? qsTranslate("SVS::ExpressionSpinBox", "Step Up") : qsTranslate("SVS::ExpressionSpinBox", "Step Down")
        onClicked: field.step(up ? 1 : -1)
        contentItem: EditorIcon {
            glyph: arrow.up ? "chevron_up_16_regular" : "chevron_down_16_regular"
            tint: Theme.controlForegroundDefault
        }
        background: ControlSurface {
            fill: arrow.pressed ? Theme.controlFillPressed :
                  arrow.hovered ? Theme.controlFillHover : "transparent"
            radius: UiMetrics.fieldRadius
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
            if (steps) {
                field.forceActiveFocus(Qt.MouseFocusReason)
                field.step(event.modifiers & Qt.ControlModifier ? 10 * steps : steps)
            }
            event.accepted = true
        }
    }
    menuStep: steps => field.step(steps)
    Connections {
        target: field.editContext
        function onFocusLost() { field.finish() }
    }
    function dismissMenu(): bool {
        return editContext.close()
    }
}
