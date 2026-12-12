pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Item {
    id: strip
    implicitWidth: buttons.implicitWidth + 6
    implicitHeight: buttons.implicitHeight
    Layout.fillHeight: true

    required property QtObject controller
    property point windowOrigin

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
                source: Icons.source(button.glyph,
                        button.enabled ? Theme.iconPrimary : Theme.iconDisabled,
                        Screen.devicePixelRatio)
            }
        }
        background: Rectangle {
            radius: 6
            color: !button.enabled ? "transparent" : button.down ? Theme.accentMuted
                   : button.hovered ? Theme.accentSubtle : "transparent"
        }
        onHoveredChanged: strip.controller.showHint(hovered ? text : "", button)
        onPressed: strip.controller.showHint("", null)
    }

    Row {
        id: buttons
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        ActionButton {
            objectName: "btnSave"
            text: qsTranslate("ActionButtonsView", "Save Project")
            glyph: "save_16_regular"
            onClicked: strip.controller.saveTriggered()
        }
        ActionButton {
            objectName: "btnUndo"
            text: strip.controller.undoLabel
            enabled: strip.controller.canUndo
            glyph: "arrow_undo_16_regular"
            onClicked: strip.controller.undoTriggered()
        }
        ActionButton {
            objectName: "btnRedo"
            text: strip.controller.redoLabel
            enabled: strip.controller.canRedo
            glyph: "arrow_redo_16_regular"
            onClicked: strip.controller.redoTriggered()
        }
    }
}
