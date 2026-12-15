pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.CheckBox {
    id: box
    property string mnemonicText: ""
    text: mnemonicText.replace(/&&|&/g, mark => mark === "&&" ? mark : "")
    Accessible.name: mnemonicText ? text.replace(/&&/g, "&") : text
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    spacing: 6
    padding: 0
    leftPadding: indicator.width + spacing
    implicitWidth: leftPadding + Math.ceil(implicitContentWidth)
    implicitHeight: Math.max(indicator.height, contentItem.implicitHeight)
    indicator: ControlSurface {
        readonly property bool marked: box.checkState !== Qt.Unchecked
        width: 16
        height: width
        y: Math.floor((box.height - height) / 2)
        radius: 4
        fill: {
            if (marked)
                return !box.enabled ? Theme.controlFillCheckedDisabled
                                  : box.down ? Theme.controlFillCheckedPressed
                                  : box.hovered ? Theme.controlFillCheckedHover : Theme.controlFillChecked
            return box.down ? Theme.checkBoxFillUncheckedPressed
                              : box.hovered ? Theme.checkBoxFillUncheckedHover : Theme.checkBoxFillUnchecked
        }
        stroke: !box.enabled && !marked ? Theme.controlBorderDisabled : "transparent"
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
            color: Theme.selectionText
        }
    }
    contentItem: MnemonicLabel {
        sourceText: box.mnemonicText || box.text.replace(/&/g, "&&")
        font: box.font
        elide: Qt.ElideNone
        color: box.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled
    }
}
