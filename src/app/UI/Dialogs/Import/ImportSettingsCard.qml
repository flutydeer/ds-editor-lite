pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: card
    property string title
    default property alias contents: rows.data
    readonly property int headingHeight: 20
    readonly property int headingGap: 6

    width: parent ? parent.width : implicitWidth
    implicitWidth: 294
    implicitHeight: (title.length > 0 ? headingHeight + headingGap : 0) + panel.height

    ThemedLabel {
        id: heading
        x: 10
        width: Math.max(0, card.width - x - 10)
        height: card.headingHeight
        visible: card.title.length > 0
        text: card.title
        font: UiMetrics.labelFont(ControlStyle.controlFont, 15)
        color: Theme.textSecondary
        elide: Qt.ElideRight
    }
    Item {
        id: panel
        y: heading.visible ? card.headingHeight + card.headingGap : 0
        width: card.width
        height: rows.height

        ControlSurface {
            anchors.fill: parent
            radius: UiMetrics.panelRadius
            fill: Theme.surfacePanel
        }
        Column {
            id: rows
            width: parent.width
        }
    }
}
