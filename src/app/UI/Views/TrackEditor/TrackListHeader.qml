pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Item {
    id: root
    readonly property font controlFont: ScreenControlStyle.controlFont
    required property var newTrack
    required property var options
    required property var timeLane
    required property var tempoLane
    required property var signatureLane
    readonly property point windowOrigin: Geometry.sceneOrigin(root)

    Rectangle {
        anchors.fill: parent
        topLeftRadius: 6
        color: Theme.editorTrackListHeader
    }

    component HeaderButton: Basic.Button {
        id: button
        required property string glyph
        width: 28
        height: 28
        anchors.verticalCenter: parent.verticalCenter
        padding: 0
        hoverEnabled: true
        Accessible.name: text
        HoverHandler { id: pointer }
        ScreenToolTip {
            parent: button
            pointerPosition: pointer.point.position
            text: button.text
            visible: root.visible && button.hovered && !button.down && !laneMenu.visible
        }
        background: ScreenControlShape {
            originRoot: root
            rootOrigin: root.windowOrigin
            radius: 6
            fill: button.down ? Theme.accentMuted
                  : button.hovered ? Theme.accentSubtle : "transparent"
            focusColor: button.visualFocus && Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
                        ? button.palette.highlight : "transparent"
        }
        contentItem: Item {
            PixelAlignedImage {
                readonly property real dpr: Screen.devicePixelRatio
                originRoot: root
                rootOrigin: root.windowOrigin
                width: 16
                height: 16
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2
                source: Icons.source(button.glyph, Theme.iconPrimary, dpr)
            }
        }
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
