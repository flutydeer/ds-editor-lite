pragma ComponentBehavior: Bound
import QtQuick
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
    ScreenLabel {
        id: heading
        x: card.sidePadding
        width: parent.width - 2 * card.sidePadding
        height: visible ? implicitHeight : 0
        visible: card.title.length > 0
        text: card.title
        font: card.form.labelFont(15)
        color: card.form.colors["text.secondary"]
        backgroundColor: card.form.colors["surface.window"]
        originRoot: card.form
        rootOrigin: card.form.rootOrigin
    }
    Item {
        id: panel
        y: heading.visible ? heading.height + 6 : 0
        width: parent.width
        height: card.rowsHeight + 2 * card.rowPadding
        ScreenControlShape {
            anchors.fill: parent
            fill: card.form.colors["surface.panel"]
            radius: 8
            originRoot: card.form
            rootOrigin: card.form.rootOrigin
        }
        Column {
            id: entries
            x: card.sidePadding
            y: card.rowPadding
            width: parent.width - 2 * card.sidePadding
        }
    }
}
