pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/ScreenGeometry.js" as Geometry

Item {
    id: form
    readonly property font controlFont: ScreenControlStyle.controlFont
    required property url warningIcon
    readonly property point rootOrigin: Geometry.sceneOrigin(form)
    property int motionDuration: 250
    property real minimumContentWidth: 0
    property real minimumContentHeight: implicitHeight
}
