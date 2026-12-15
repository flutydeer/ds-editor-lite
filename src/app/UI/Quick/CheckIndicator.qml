pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme

ControlSurface {
    id: indicator
    required property int checkState
    property bool radio: false
    property bool hovered: false
    property bool down: false
    readonly property bool marked: checkState !== Qt.Unchecked
    implicitWidth: 16
    implicitHeight: implicitWidth
    radius: radio ? width / 2 : 4
    fill: {
        if (marked)
            return !enabled ? Theme.controlFillCheckedDisabled
                 : down ? Theme.controlFillCheckedPressed
                 : hovered ? Theme.controlFillCheckedHover : Theme.controlFillChecked
        return down ? Theme.checkBoxFillUncheckedPressed
             : hovered ? Theme.checkBoxFillUncheckedHover : Theme.checkBoxFillUnchecked
    }
    stroke: !enabled && !marked ? Theme.controlBorderDisabled : "transparent"
    Image {
        anchors.fill: parent
        visible: !indicator.radio && indicator.checkState === Qt.Checked
        source: visible ? "qrc:/svg/checkbox/check-line-padded.svg" : ""
        sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
    }
    Rectangle {
        anchors.centerIn: parent
        width: 8
        height: indicator.radio ? width : 2
        radius: height / 2
        visible: indicator.radio ? indicator.marked : indicator.checkState === Qt.PartiallyChecked
        color: Theme.selectionText
    }
}
