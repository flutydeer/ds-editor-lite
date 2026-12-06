pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui" as Ui

Item {
    id: section
    required property Item originRoot
    required property point rootOrigin
    required property var colors
    required property font controlFont
    required property string title
    default property alias sectionContent: body.data
    Rectangle {
        x: label.x + label.width + 2
        y: 8
        width: Math.max(0, section.width - x)
        height: 1
        color: section.colors["border.default"]
    }
    Ui.ScreenLabel {
        id: label
        x: 2; y: 0
        width: implicitWidth; height: implicitHeight
        text: section.title; color: section.colors["text.primary"]
        font: section.controlFont
        backgroundColor: section.colors["surface.window"]
        originRoot: section.originRoot; rootOrigin: section.rootOrigin
    }
    Item {
        id: body
        x: 8; y: 25
        width: Math.max(0, section.width - 16)
        height: Math.max(0, section.height - y - 8)
    }
}
