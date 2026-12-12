pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/ScreenGeometry.js" as Geometry

Item {
    id: form
    readonly property font controlFont: ScreenControlStyle.controlFont
    required property QtObject dialog
    readonly property url warningIcon: dialog.warningIcon
    readonly property point rootOrigin: Geometry.sceneOrigin(form)
    readonly property int motionDuration: Math.trunc(250 * dialog.motionScale)
    readonly property size contentMinimum: Qt.size(minimumContentWidth, minimumContentHeight)
    onContentMinimumChanged: if (dialog) dialog.setContentMinimum(contentMinimum.width, contentMinimum.height)
    Component.onCompleted: dialog.setContentMinimum(minimumContentWidth, minimumContentHeight)
    property real minimumContentWidth: 0
    property real minimumContentHeight: implicitHeight
}
