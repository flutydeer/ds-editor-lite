pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: bar
    signal appearanceChanged()
    signal pressedCommand(QtObject command)
    property var tipColors: ({})
    property var tip: null
    function setHint(control, point, visible) {
        if (!visible) {
            if (tip && tip.parent === control) tip.close()
            return
        }
        if (!tip) {
            const component = Qt.createComponent("qrc:/ui/ScreenToolTip.qml")
            if (component.status !== Component.Ready) return
            tip = component.createObject(bar, { colors: bar.tipColors, pointerPosition: point })
        }
        tip.parent = control
        tip.pointerPosition = point
        tip.colors = bar.tipColors
        tip.text = control.hint
        tip.visible = true
    }
    function addCommand(command) {
        return delegate.createObject(bar, { command: command })
    }
    Component {
        id: delegate
        Basic.AbstractButton {
            id: button
            required property QtObject command
            property string hint
            objectName: command ? command.objectName : ""
            hoverEnabled: true
            // An embedded command owns its mnemonic, accessible name and Tab position.
            focusPolicy: Qt.NoFocus
            Accessible.ignored: true
            padding: 0
            contentItem: null
            background: null
            onDownChanged: bar.appearanceChanged()
            onHoveredChanged: bar.appearanceChanged()
            onVisualFocusChanged: bar.appearanceChanged()
            onPressed: bar.pressedCommand(command)
            onClicked: if (command) command.click()
            HoverHandler {
                id: hintPointer
                enabled: button.hint.length > 0
                onHoveredChanged: bar.setHint(button, point.position, hovered && button.enabled)
            }
            Component.onDestruction: bar.setHint(button, Qt.point(0, 0), false)
        }
    }
}
