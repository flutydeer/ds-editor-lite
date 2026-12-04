pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ScrollBar {
    id: bar
    required property var colors
    height: 16
    padding: hovered ? 5 : 6
    contentItem: Rectangle {
        radius: 2
        color: bar.colors[bar.pressed ? "scrollbar.handlePressed"
                          : bar.hovered ? "scrollbar.handleHover" : "scrollbar.handle"]
    }
}
