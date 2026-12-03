pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.CheckBox {
    id: box
    required property var colors
    required property Item originRoot
    property color underlyingColor: colors["surface.window"]
    property point rootOrigin: Qt.point(0, 0)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    spacing: 6
    padding: 0
    leftPadding: indicator.width + spacing
    implicitWidth: leftPadding + contentItem.implicitWidth
    implicitHeight: Math.max(indicator.height, contentItem.implicitHeight)
    indicator: ScreenControlShape {
        width: 16
        height: width
        y: Math.floor((box.height - height) / 2)
        radius: 4
        originRoot: box.originRoot
        rootOrigin: box.rootOrigin
        fill: {
            if (box.checked)
                return box.colors[!box.enabled ? "control.fill.checkedDisabled"
                                  : box.down ? "control.fill.checkedPressed"
                                  : box.hovered ? "control.fill.checkedHover" : "control.fill.checked"]
            return box.colors[box.down ? "checkBox.fill.uncheckedPressed"
                              : box.hovered ? "checkBox.fill.uncheckedHover" : "checkBox.fill.unchecked"]
        }
        stroke: !box.enabled && !box.checked ? box.colors["control.border.disabled"] : "transparent"
        Image {
            anchors.fill: parent
            visible: box.checked
            source: "qrc:/svg/checkbox/check-line-padded.svg"
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
        }
    }
    contentItem: ScreenLabel {
        text: box.text
        font: box.font
        elide: Qt.ElideNone
        color: box.colors[box.enabled ? "control.foreground.default" : "control.foreground.disabled"]
        backgroundColor: box.underlyingColor
        originRoot: box.originRoot
        rootOrigin: box.rootOrigin
    }
}
