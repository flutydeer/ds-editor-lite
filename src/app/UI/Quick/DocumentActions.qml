pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Item {
    id: strip
    implicitWidth: buttons.implicitWidth + 6
    implicitHeight: buttons.implicitHeight
    Layout.fillHeight: true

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
    signal hintRequested(string label, Item source)

    component ActionButton: Basic.Button {
        id: button
        required property string glyph
        width: 30
        height: 30
        padding: 0
        hoverEnabled: true
        contentItem: Item {
            PixelAlignedImage {
                width: 16
                height: 16
                originRoot: strip
                rootOrigin: strip.windowOrigin
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2
                source: "image://editor-icons/" + button.glyph + "/16/"
                        + (button.enabled ? strip.iconColor : strip.disabledIconColor).toString().slice(1)
                        + "/" + Screen.devicePixelRatio
            }
        }
        background: Rectangle {
            radius: 6
            color: !button.enabled ? "transparent" : button.down ? strip.pressedColor
                   : button.hovered ? strip.hoverColor : "transparent"
        }
        onHoveredChanged: strip.hintRequested(hovered ? text : "", button)
        onPressed: strip.hintRequested("", null)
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
