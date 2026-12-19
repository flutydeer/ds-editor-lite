pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import ".."

Item {
    id: card
    required property Item form
    property string title
    default property alias rows: entries.data
    implicitHeight: panel.y + panel.height
    readonly property int sidePadding: 10
    readonly property int rowPadding: 5
    // Wrapping depends on the allocated width. Keep it out of the width calculation.
    readonly property real minimumWidth: {
        let widest = heading.implicitWidth
        for (const row of entries.children)
            if (row.visible) widest = Math.max(widest, row.implicitWidth)
        return widest + 2 * sidePadding
    }
    readonly property real rowsHeight: {
        let height = 0
        for (const row of entries.children)
            if (row.visible) height += row.implicitHeight
        return height
    }
    ThemedLabel {
        id: heading
        x: card.sidePadding
        width: parent.width - 2 * card.sidePadding
        height: visible ? implicitHeight : 0
        visible: card.title.length > 0
        text: card.title
        font: card.form.labelFont(UiMetrics.headingPixels)
        color: Theme.textSecondary
    }
    Item {
        id: panel
        y: heading.visible ? heading.height + 6 : 0
        width: parent.width
        height: card.rowsHeight + 2 * card.rowPadding
        ControlSurface {
            anchors.fill: parent
            fill: Theme.surfacePanel
            radius: UiMetrics.panelRadius
        }
        Column {
            id: entries
            x: card.sidePadding
            y: card.rowPadding
            width: parent.width - 2 * card.sidePadding
        }
    }
}
