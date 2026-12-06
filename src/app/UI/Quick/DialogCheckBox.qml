pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.CheckBox {
    id: box
    required property var colors
    property Item originRoot: box
    property color underlyingColor: colors["surface.window"]
    property point rootOrigin: Qt.point(0, 0)
    property string mnemonicText: ""
    text: mnemonicText.replace(/&&|&/g, mark => mark === "&&" ? mark : "")
    Accessible.name: mnemonicText ? text.replace(/&&/g, "&") : text
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    spacing: 6
    padding: 0
    leftPadding: indicator.width + spacing
    // The platform checkbox reserves room for the disabled label's etched edge in either state.
    readonly property int labelMargin: mnemonicText || text ? ScreenControlStyle.disabledTextMargin : 0
    implicitWidth: leftPadding + contentItem.implicitWidth + labelMargin
    implicitHeight: Math.max(indicator.height, contentItem.implicitHeight + labelMargin)
    indicator: ScreenControlShape {
        readonly property bool marked: box.checkState !== Qt.Unchecked
        width: 16
        height: width
        y: Math.floor((box.height - height) / 2)
        radius: 4
        originRoot: box.originRoot
        rootOrigin: box.rootOrigin
        fill: {
            if (marked)
                return box.colors[!box.enabled ? "control.fill.checkedDisabled"
                                  : box.down ? "control.fill.checkedPressed"
                                  : box.hovered ? "control.fill.checkedHover" : "control.fill.checked"]
            return box.colors[box.down ? "checkBox.fill.uncheckedPressed"
                              : box.hovered ? "checkBox.fill.uncheckedHover" : "checkBox.fill.unchecked"]
        }
        stroke: !box.enabled && !marked ? box.colors["control.border.disabled"] : "transparent"
        Image {
            anchors.fill: parent
            visible: box.checkState === Qt.Checked
            source: "qrc:/svg/checkbox/check-line-padded.svg"
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
        }
        Rectangle {
            anchors.centerIn: parent
            width: 8
            height: 2
            radius: 1
            visible: box.checkState === Qt.PartiallyChecked
            color: box.colors["selection.text"]
        }
    }
    contentItem: ScreenLabel {
        text: box.mnemonicText || box.text
        mnemonicFlags: box.mnemonicText ? platformMnemonicFlags : 0
        font: box.font
        elide: Qt.ElideNone
        color: box.colors[box.enabled ? "control.foreground.default" : "control.foreground.disabled"]
        backgroundColor: box.underlyingColor
        originRoot: box.originRoot
        rootOrigin: box.rootOrigin
    }
}
