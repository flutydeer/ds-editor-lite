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
        x: 0; y: 8; width: section.width; height: 1
        color: section.colors["border.default"]
    }
    Rectangle {
        width: label.implicitWidth + 4; height: label.implicitHeight
        color: section.colors["surface.window"]
    }
    Ui.ScreenLabel {
        id: label
        x: 2; y: 0
        width: implicitWidth; height: implicitHeight
        text: section.title; color: section.colors["text.primary"]
        font.family: section.controlFont.family; font.pointSize: 10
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
