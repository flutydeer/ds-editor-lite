pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Ui

Item {
    id: section
    required property font controlFont
    required property string title
    default property alias sectionContent: body.data
    PixelAlignedRect {
        edge: Qt.TopEdge
        x: label.x + label.width + 2
        y: 8
        width: Math.max(0, section.width - x)
        height: 1
        color: Theme.borderDefault
    }
    Ui.ThemedLabel {
        id: label
        x: 2; y: 0
        width: implicitWidth; height: implicitHeight
        text: section.title; color: Theme.textPrimary
        font: section.controlFont
    }
    Item {
        id: body
        x: 8; y: 25
        width: Math.max(0, section.width - 16)
        height: Math.max(0, section.height - y - 8)
    }
}
