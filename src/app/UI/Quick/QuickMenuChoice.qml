pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls

MenuEntry {
    id: choice
    required property font menuFont
    property bool marked: false
    property string glyph
    font: menuFont
    implicitWidth: Math.max(114, contentItem.implicitWidth + (subMenu ? 58 : 44))
    implicitHeight: ControlStyle.menuRowHeight(menuFont)
    leftPadding: 32
    rightPadding: subMenu ? 24 : 6
    topPadding: 5
    bottomPadding: 5
    Accessible.name: text
    readonly property color ink: enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
    arrow: EditorIcon {
        x: choice.mirrored ? 7 : choice.width - width - 7
        y: Math.floor((choice.height - height) / 2)
        side: 14
        visible: choice.subMenu !== null
        mirror: choice.mirrored
        glyph: visible ? "chevron_right_16_regular" : ""
        tint: choice.ink
    }
    contentItem: Text {
        text: choice.text
        font: choice.font
        color: choice.ink
        verticalAlignment: Text.AlignVCenter
    }
    indicator: EditorIcon {
        x: 6
        anchors.verticalCenter: parent.verticalCenter
        glyph: choice.glyph || (choice.marked ? "checkmark_16_filled" : "")
        visible: !!glyph
        tint: choice.ink
    }
    background: Rectangle {
        radius: UiMetrics.fieldRadius
        color: choice.enabled && choice.highlighted ? Theme.controlFillHover : "transparent"
    }
}
