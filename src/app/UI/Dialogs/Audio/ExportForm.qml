pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

Item {
    readonly property font controlFont: ControlStyle.controlFont
    required property QtObject dialog
    readonly property url warningIcon: dialog.warningIcon
    readonly property int motionDuration: Math.trunc(250 * dialog.motionScale)
    readonly property size contentMinimum: Qt.size(minimumContentWidth, minimumContentHeight)
    onContentMinimumChanged: if (dialog) dialog.setContentMinimum(contentMinimum.width, contentMinimum.height)
    Component.onCompleted: dialog.setContentMinimum(minimumContentWidth, minimumContentHeight)
    property real minimumContentWidth: 0
    property real minimumContentHeight: implicitHeight
}
