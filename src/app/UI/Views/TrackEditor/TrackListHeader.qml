pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: root
    readonly property font controlFont: ControlStyle.controlFont
    required property var newTrack
    required property var options
    required property var timeLane
    required property var tempoLane
    required property var signatureLane

    Rectangle {
        anchors.fill: parent
        topLeftRadius: UiMetrics.itemRadius
        color: Theme.editorTrackListHeader
    }

    component HeaderButton: ToolbarIconButton {
        id: button
        anchors.verticalCenter: parent.verticalCenter
        HoverToolTip {
            text: button.text
            pressed: button.down || laneMenu.visible
        }
        fill: down ? Theme.accentMuted : hovered ? Theme.accentSubtle : "transparent"
        focusColor: visualFocus && Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
                    ? palette.highlight : "transparent"
    }
    HeaderButton {
        objectName: "btnNewTrack"
        anchors.left: parent.left
        anchors.leftMargin: 4
        text: root.newTrack.text
        glyph: "add_16_regular"
        onClicked: root.newTrack.trigger()
    }
    HeaderButton {
        id: optionsButton
        objectName: "btnLaneOptions"
        anchors.right: parent.right
        anchors.rightMargin: 4
        text: root.options.text
        glyph: "more_horizontal_24_regular"
        Accessible.role: Accessible.ButtonMenu
        down: pressed || laneMenu.visible
        onClicked: laneMenu.openBelow(optionsButton)
    }

    component LaneChoice: QuickMenuChoice {
        required property var command
        objectName: "menu_" + command.objectName
        text: command.text
        menuFont: root.controlFont
        leftPadding: 28
        marked: command.checked
        Accessible.checkable: true
        Accessible.checked: marked
        onTriggered: command.trigger()
    }
    QuickActionMenu {
        id: laneMenu
        controlFont: root.controlFont
        FontMetrics { id: measure; font: root.controlFont }
        measuredWidth: rowWidth(Math.ceil(Math.max(measure.advanceWidth(root.timeLane.text),
                             measure.advanceWidth(root.tempoLane.text), measure.advanceWidth(root.signatureLane.text))), false, 20)
        objectName: "laneVisibilityMenu"
        LaneChoice { command: root.timeLane }
        LaneChoice { command: root.tempoLane }
        LaneChoice { command: root.signatureLane }
    }
}
