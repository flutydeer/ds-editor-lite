pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

FocusTapObserver {
    id: observer
    anchors.fill: parent
    overlay: Basic.Overlay.overlay
    property bool fieldsAndListsOnly: false

    function focusArea(item: Item): Item {
        const textInput = item instanceof TextInput || item instanceof TextEdit
        for (let ancestor = item; ancestor && ancestor !== parent; ancestor = ancestor.parent) {
            if (ancestor instanceof Basic.ComboBox || ancestor instanceof Basic.SpinBox ||
                (!textInput && (ancestor instanceof ListView || ancestor instanceof TableView)))
                return ancestor
        }
        return item.keyboardFocusArea ?? item
    }

    function containsPosition(item: Item, position: point): bool {
        if (!item || !item.visible || !item.contains(item.mapFromItem(null, position)))
            return false
        for (let ancestor = item.parent; ancestor && ancestor !== parent; ancestor = ancestor.parent) {
            if (ancestor.clip && !ancestor.contains(ancestor.mapFromItem(null, position)))
                return false
        }
        return true
    }

    function containsInput(area: Item, position: point): bool {
        if (!containsPosition(area, position))
            return false
        if (area instanceof ListView || area instanceof TableView) {
            if (containsPosition(area.Basic.ScrollBar.vertical, position) ||
                containsPosition(area.Basic.ScrollBar.horizontal, position))
                return true
            const content = area.contentItem.mapFromItem(null, position)
            return area instanceof ListView ? area.indexAt(content.x, content.y) >= 0
                                            : area.cellAtPosition(content).x >= 0
        }
        return true
    }

    onTapped: (previous, position) => {
        const area = focusArea(previous)
        if (fieldsAndListsOnly && !(previous instanceof TextInput || previous instanceof TextEdit ||
                                   area instanceof ListView || area instanceof TableView))
            return
        if (!containsInput(area, position))
            parent.forceActiveFocus(Qt.MouseFocusReason)
    }
}
