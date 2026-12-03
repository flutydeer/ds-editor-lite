pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: bar
    signal appearanceChanged()
    signal pressedCommand(QtObject command)
    signal activateDefault()
    signal cancelRequested()
    property var tipColors: ({})
    property bool widgetHandlesKeys: false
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
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: bar.visible && !bar.widgetHandlesKeys
        onActivated: bar.activateDefault()
    }
    Shortcut {
        sequences: [StandardKey.Cancel]
        enabled: bar.visible && !bar.widgetHandlesKeys
        onActivated: bar.cancelRequested()
    }
    Component {
        id: delegate
        Basic.AbstractButton {
            id: button
            required property QtObject command
            property string commandText
            property string hint
            objectName: command ? command.objectName : ""
            hoverEnabled: true
            // An embedded command owns its mnemonic, accessible name and Tab position.
            text: bar.widgetHandlesKeys ? "" : commandText
            focusPolicy: bar.widgetHandlesKeys ? Qt.NoFocus : Qt.StrongFocus
            Accessible.ignored: bar.widgetHandlesKeys
            padding: 0
            contentItem: null
            background: null
            onDownChanged: bar.appearanceChanged()
            onHoveredChanged: bar.appearanceChanged()
            onVisualFocusChanged: bar.appearanceChanged()
            onPressed: if (bar.widgetHandlesKeys) bar.pressedCommand(command)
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
