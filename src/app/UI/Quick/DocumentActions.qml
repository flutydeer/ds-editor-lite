pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Item {
    id: strip
    implicitWidth: buttons.implicitWidth + 6
    implicitHeight: buttons.implicitHeight
    Layout.fillHeight: true

    required property QtObject controller

    component ActionButton: Basic.Button {
        id: button
        required property string glyph
        width: 30
        height: 30
        padding: 0
        hoverEnabled: true
        contentItem: EditorIcon {
            glyph: button.glyph
            tint: button.enabled ? Theme.iconPrimary : Theme.iconDisabled
        }
        background: Rectangle {
            radius: UiMetrics.itemRadius
            color: !button.enabled ? "transparent" : button.down ? Theme.accentMuted
                   : button.hovered ? Theme.accentSubtle : "transparent"
        }
        onHoveredChanged: strip.controller.showHint(hovered ? text : "", button)
        onPressed: strip.controller.showHint("", null)
    }

    Row {
        id: buttons
        anchors.verticalCenter: parent.verticalCenter
        spacing: UiMetrics.tightSpacing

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
