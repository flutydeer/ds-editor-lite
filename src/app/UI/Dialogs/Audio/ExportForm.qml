pragma ComponentBehavior: Bound
import QtQuick

Item {
    required property var colors
    required property font controlFont
    required property url warningIcon
    property point rootOrigin: Qt.point(0, 0)
    property int motionDuration: 250
    property real minimumContentWidth: 0
    property real minimumContentHeight: implicitHeight
}
