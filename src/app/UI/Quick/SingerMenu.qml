pragma ComponentBehavior: Bound
import QtQuick

QuickActionMenu {
    id: menu
    property QtObject source
    property bool populated: false
    onControlFontChanged: populated = false
    Connections {
        target: menu.source
        function onItemsPopulated() {
            menu.populated = false
            if (menu.visible)
                menu.dismiss()
        }
    }

    function openFor(anchor: Item, actions: QtObject) {
        // Check marks follow the live actions. A different track owns different commands.
        if (!populated || source !== actions) {
            source = actions
            setEntries(actions.entries())
            populated = true
        }
        openBelow(anchor)
    }
}
