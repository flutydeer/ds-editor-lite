pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: strip
    implicitWidth: buttons.implicitWidth + 6
    implicitHeight: buttons.implicitHeight

    required property color iconColor
    required property color disabledIconColor
    required property color hoverColor
    required property color pressedColor
    required property string saveLabel
    required property string undoLabel
    required property string redoLabel
    property bool canUndo: false
    property bool canRedo: false
    property point windowOrigin
    signal saveRequested()
    signal undoRequested()
    signal redoRequested()
    signal hintRequested(string label)

    component ActionButton: Basic.Button {
        id: button
        required property string glyph
        width: 30
        height: 30
        padding: 0
        hoverEnabled: true
        contentItem: Item {
            Image {
                width: 16
                height: 16
                readonly property real scaleFactor: Screen.devicePixelRatio
                readonly property real originX: strip.windowOrigin.x + buttons.x + button.x
                readonly property real originY: strip.windowOrigin.y + buttons.y + button.y
                x: Math.round((originX + (parent.width - width) / 2) * scaleFactor) / scaleFactor - originX
                y: Math.round((originY + (parent.height - height) / 2) * scaleFactor) / scaleFactor - originY
                source: "image://editor-icons/" + button.glyph + "/16/"
                        + (button.enabled ? strip.iconColor : strip.disabledIconColor).toString().slice(1)
                        + "/" + scaleFactor
                smooth: false
            }
        }
        background: Rectangle {
            radius: 6
            color: !button.enabled ? "transparent" : button.down ? strip.pressedColor
                   : button.hovered ? strip.hoverColor : "transparent"
        }
        onHoveredChanged: strip.hintRequested(hovered ? text : "")
        onPressed: strip.hintRequested("")
    }

    Row {
        id: buttons
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        ActionButton {
            objectName: "btnSave"
            text: strip.saveLabel
            glyph: "save_16_regular"
            onClicked: strip.saveRequested()
        }
        ActionButton {
            objectName: "btnUndo"
            text: strip.undoLabel
            enabled: strip.canUndo
            glyph: "arrow_undo_16_regular"
            onClicked: strip.undoRequested()
        }
        ActionButton {
            objectName: "btnRedo"
            text: strip.redoLabel
            enabled: strip.canRedo
            glyph: "arrow_redo_16_regular"
            onClicked: strip.redoRequested()
        }
    }
}
