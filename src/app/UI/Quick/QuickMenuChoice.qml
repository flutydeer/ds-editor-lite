pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.MenuItem {
    id: choice
    required property var colors
    required property font menuFont
    property bool marked: false
    property string glyph
    font: menuFont
    implicitWidth: Math.max(114, contentItem.implicitWidth + (subMenu ? 58 : 44))
    implicitHeight: PopupWindowStyle.menuRowHeight(menuFont)
    leftPadding: 32
    rightPadding: subMenu ? 24 : 6
    topPadding: 5
    bottomPadding: 5
    Accessible.name: text
    readonly property color ink: enabled ? colors["text.primary"] : colors["control.foreground.disabled"]
    arrow: PixelAlignedImage {
        x: choice.mirrored ? 7 : choice.width - width - 7
        y: Math.floor((choice.height - height) / 2)
        width: 14
        height: 14
        visible: choice.subMenu !== null
        mirror: choice.mirrored
        source: visible ? "image://editor-icons/chevron_right_16_regular/14/"
                          + choice.ink.toString().slice(1) + "/" + Screen.devicePixelRatio + "/svg" : ""
    }
    contentItem: Text {
        text: choice.text
        font: choice.font
        color: choice.ink
        verticalAlignment: Text.AlignVCenter
        renderType: Text.NativeRendering
    }
    indicator: PixelAlignedImage {
        x: 6
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        readonly property string iconName: choice.glyph || (choice.marked ? "checkmark_16_filled" : "")
        visible: iconName !== ""
        source: visible ? "image://editor-icons/" + iconName + "/16/"
                          + choice.ink.toString().slice(1) + "/" + Screen.devicePixelRatio : ""
    }
    background: Rectangle {
        radius: 4
        color: choice.highlighted ? choice.colors["control.fill.hover"] : "transparent"
    }
}
