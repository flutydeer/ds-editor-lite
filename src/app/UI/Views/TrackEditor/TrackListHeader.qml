pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: root
    required property var colors
    required property font controlFont
    required property var newTrack
    required property var options
    required property var timeLane
    required property var tempoLane
    required property var signatureLane
    property point windowOrigin

    Rectangle {
        anchors.fill: parent
        topLeftRadius: 6
        color: root.colors["editor.trackListHeader"]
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
            colors: root.colors
            text: button.text
            visible: root.visible && button.hovered && !button.down && !laneMenu.visible
        }
        background: ScreenControlShape {
            originRoot: root
            rootOrigin: root.windowOrigin
            radius: 6
            fill: button.down ? root.colors["accent.muted"]
                  : button.hovered ? root.colors["accent.subtle"] : "transparent"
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
                source: "image://editor-icons/" + button.glyph + "/16/"
                        + root.colors.icon.toString().slice(1) + "/" + dpr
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
        onClicked: laneMenu.popup(optionsButton, 0, optionsButton.height)
    }

    component LaneChoice: QuickMenuChoice {
        required property var command
        objectName: "menu_" + command.objectName
        text: command.text
        colors: root.colors
        menuFont: root.controlFont
        marked: command.checked
        Accessible.checkable: true
        Accessible.checked: marked
        onTriggered: command.trigger()
    }
    Basic.Menu {
        id: laneMenu
        FontMetrics { id: measure; font: root.controlFont }
        width: 12 + Math.max(114, 44 + Math.max(measure.advanceWidth(root.timeLane.text),
                         measure.advanceWidth(root.tempoLane.text), measure.advanceWidth(root.signatureLane.text)))
        objectName: "laneVisibilityMenu"
        popupType: Basic.Popup.Window
        padding: 6
        font: root.controlFont
        background: Rectangle {
            color: root.colors["surface.popup"]
            border.color: root.colors["control.border.default"]
        }
        LaneChoice { command: root.timeLane }
        LaneChoice { command: root.tempoLane }
        LaneChoice { command: root.signatureLane }
    }
}
