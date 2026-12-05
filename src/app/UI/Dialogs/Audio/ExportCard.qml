pragma ComponentBehavior: Bound
import QtQuick
import ".."

Item {
    id: card
    required property Item form
    property string title
    default property alias rows: entries.data
    implicitHeight: panel.y + panel.height
    readonly property real minimumWidth: {
        let widest = heading.implicitWidth
        for (const row of entries.children)
            if (row.visible) widest = Math.max(widest, row.implicitWidth)
        return widest + 20
    }
    function prepareForSizing() {
        entries.forceLayout()
    }
    ScreenLabel {
        id: heading
        x: 10
        width: parent.width - 20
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
        height: entries.implicitHeight + 10
        ScreenControlShape {
            anchors.fill: parent
            fill: card.form.colors["surface.panel"]
            radius: 8
            originRoot: card.form
            rootOrigin: card.form.rootOrigin
        }
        Column { id: entries; x: 10; y: 5; width: parent.width - 20 }
    }
}
