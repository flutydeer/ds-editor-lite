pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "MenuContents.js" as MenuContents

ThemedMenu {
    id: menu
    required property Item strip
    required property QtObject presenter
    required property QtObject sourceMenu
    property int anchorIndex: -1
    readonly property bool topLevel: anchorIndex >= 0
    property bool prepared: false
    property bool keyboardNavigation: false
    property var spec: ({})
    cascade: true
    modal: false
    dim: false
    focus: true
    margins: 0
    padding: spec.inset ?? 0
    implicitWidth: Math.max(1, spec.width ?? 1)
    implicitHeight: Math.max(1, Math.min(Screen.desktopAvailableHeight, spec.height ?? 1))
    delegate: ApplicationMenuRow { menuOwner: menu }

    function rowKind(row) {
        return row.separator ? 0 : row.hasChildren ? 2 : 1
    }
    function itemKind(item) {
        return "rowHeight" in item ? 0 : item.subMenu ? 2 : 1
    }
    function updateRow(item, row) {
        if (row.separator) {
            item.rowHeight = row.height
            return
        }
        item.entry = row
        if (item.subMenu)
            item.subMenu.retarget(row)
    }
    function retarget(row) {
        sourceMenu = row.children
        title = row.command ? row.labelFor(row.command.text) : ""
        prepared = false
    }
    function rebuild() {
        spec = presenter.prepare(sourceMenu)
        const rows = spec.rows ?? []
        const sameActions = rows.length === count && rows.every((row, index) => {
            const item = itemAt(index)
            return row.separator ? "rowHeight" in item : item.entry?.command === row.command
        })
        const sameShape = rows.length === count && rows.every((row, index) => {
            return rowKind(row) === itemKind(itemAt(index))
        })
        if (sameActions || sameShape) {
            rows.forEach((row, index) => updateRow(itemAt(index), row))
        } else {
            MenuContents.replace(menu, rows, createRow, createSubmenu,
                                 (item, row) => { item.entry = row })
        }
        prepared = true
    }
    function createRow(row) {
        return row.separator
            ? separatorComponent.createObject(menu.contentItem, { rowHeight: row.height })
            : rowComponent.createObject(menu.contentItem, { entry: row })
    }
    function createSubmenu(row) {
        const component = Qt.createComponent("ApplicationMenuPopup.qml")
        return component.createObject(menu, {
            strip: strip, presenter: presenter, sourceMenu: row.children,
            title: Qt.binding(() => row.command ? row.labelFor(row.command.text) : ""),
            keyboardNavigation: Qt.binding(() => menu.keyboardNavigation)
        })
    }
    function firstEnabled() {
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item.enabled && item.entry && !item.entry.separator) {
                currentIndex = i
                return
            }
        }
    }
    function prewarm(anchor: Item): bool {
        if (!anchor || prewarming || prewarmed)
            return false
        rebuild()
        const rendered = PopupWindowStyle.warmUpPopup(menu, anchor)
        prewarmed = rendered
        return rendered
    }
    onCurrentIndexChanged: {
        if (currentIndex >= 0)
            options.positionViewAtIndex(currentIndex, ListView.Contain)
        if (!prewarming && presenter && typeof presenter.currentActionChanged === "function") {
            const entry = currentIndex >= 0 ? itemAt(currentIndex) : null
            presenter.currentActionChanged(sourceMenu, entry?.modelAction ?? null)
        }
    }
    onAboutToShow: if (!prepared) rebuild()
    onOpened: {
        if (prewarming)
            return
        presenter.presented(sourceMenu, contentItem)
        if (topLevel && keyboardNavigation)
            firstEnabled()
    }
    onClosed: {
        if (prewarming) {
            prepared = false
            return
        }
        if (topLevel)
            presenter.dismissed(sourceMenu, contentItem, strip.liveMenu === menu)
        else
            presenter.dismissed(sourceMenu, contentItem)
        prepared = false
        if (topLevel)
            strip.finishedMenu(menu)
    }
    Component { id: rowComponent; ApplicationMenuRow { menuOwner: menu } }
    Component {
        id: separatorComponent
        MenuDivider {
            required property real rowHeight
            width: menu.availableWidth
            height: rowHeight
            indented: true
        }
    }
    contentItem: ListView {
        id: options
        model: menu.contentModel
        // The menu moves focus between rows and the list follows as a viewport.
        currentIndex: -1
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        Keys.onPressed: (event) => {
            if (!menu.topLevel || (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right))
                return
            const forward = event.key === Qt.Key_Right
            const selected = menu.currentIndex >= 0 ? menu.itemAt(menu.currentIndex) : null
            if (forward && selected && selected.subMenu)
                return
            menu.strip.adjacent(forward ? 1 : -1)
            event.accepted = true
        }
    }
}
