pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.MenuItem {
    id: choice
    required property var colors
    required property font menuFont
    property bool marked: false
    property string glyph
    font: menuFont
    implicitWidth: Math.max(114, contentItem.implicitWidth + (subMenu ? 58 : 44))
    implicitHeight: Math.max(24, contentItem.implicitHeight + 10)
    leftPadding: 30
    rightPadding: subMenu ? 24 : 6
    topPadding: 5
    bottomPadding: 5
    Accessible.name: text
    readonly property color ink: enabled ? colors["text.primary"] : colors["control.foreground.disabled"]
    contentItem: Text {
        text: choice.text
        font: choice.font
        color: choice.ink
        verticalAlignment: Text.AlignVCenter
        renderType: Text.NativeRendering
    }
    indicator: Image {
        x: 6
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        readonly property string iconName: choice.glyph || (choice.marked ? "checkmark_16_filled" : "")
        visible: iconName !== ""
        source: visible ? "image://editor-icons/" + iconName + "/16/"
                          + choice.ink.toString().slice(1) + "/" + Screen.devicePixelRatio : ""
        smooth: false
    }
    background: Rectangle {
        radius: 4
        color: choice.highlighted ? choice.colors["control.fill.hover"] : "transparent"
    }
}
