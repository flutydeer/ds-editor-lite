pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls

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
        heightLimit = PopupWindowStyle.availableMenuHeight(anchor)
        // Check marks follow the live actions. A different track owns different commands.
        if (!populated || source !== actions) {
            source = actions
            setEntries(actions.entries())
            contentItem.forceLayout()
            contentItem.positionViewAtBeginning()
            populated = true
        }
        openBelow(anchor)
    }
}
