pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "MenuContents.js" as MenuContents
import "ScreenGeometry.js" as Geometry

Basic.Menu {
    id: menu
    required property Item strip
    required property QtObject presenter
    required property QtObject sourceMenu
    property int anchorIndex: -1
    readonly property bool topLevel: anchorIndex >= 0
    property var openingPosition: null
    property bool prepared: false
    property bool keyboardNavigation: false
    property var spec: ({})
    readonly property point contentOrigin: Qt.point(leftPadding, topPadding)
    popupType: Basic.Popup.Window
    cascade: true
    modal: false
    dim: false
    focus: true
    margins: 0
    leftPadding: spec.left ?? 0
    rightPadding: spec.right ?? 0
    topPadding: spec.top ?? 0
    bottomPadding: spec.bottom ?? 0
    implicitWidth: Math.max(1, spec.width ?? 1)
    implicitHeight: Math.max(1, Math.min(Screen.desktopAvailableHeight, spec.height ?? 1))
    delegate: ApplicationMenuRow { menuOwner: menu }

    function rebuild() {
        spec = presenter.prepare(sourceMenu)
        const rows = spec.rows ?? []
        const sameActions = rows.length === count && rows.every((row, index) => {
            const item = itemAt(index)
            return row.separator ? "rowHeight" in item : item.entry?.command === row.command
        })
        if (sameActions) {
            rows.forEach((row, index) => {
                if (row.separator)
                    itemAt(index).rowHeight = row.height
                else
                    itemAt(index).entry = row
            })
        } else {
            MenuContents.replace(menu, rows, createRow, createSubmenu,
                                 (item, row) => { item.entry = row })
        }
        prepared = true
    }
    function openAt(anchor: Item, position: point) {
        openingPosition = anchor.mapToGlobal(position)
        popup(anchor, position)
    }
    function createRow(row) {
        return row.separator
            ? separatorComponent.createObject(menu.contentItem, { rowHeight: row.height })
            : rowComponent.createObject(menu.contentItem, { entry: row })
    }
    function createSubmenu(row) {
        const component = Qt.createComponent("ApplicationMenuPopup.qml")
        return component.createObject(menu, {
            strip: strip, presenter: presenter, sourceMenu: row.children, title: row.label,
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
    onCurrentIndexChanged: {
        if (currentIndex >= 0)
            options.positionViewAtIndex(currentIndex, ListView.Contain)
        if (presenter && typeof presenter.currentActionChanged === "function") {
            const entry = currentIndex >= 0 ? itemAt(currentIndex) : null
            presenter.currentActionChanged(sourceMenu, entry?.modelAction ?? null)
        }
    }
    onAboutToShow: if (!prepared) rebuild()
    onOpened: {
        presenter.presented(sourceMenu, contentItem)
        if (topLevel && keyboardNavigation)
            firstEnabled()
    }
    onClosed: {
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
        Basic.MenuSeparator {
            required property real rowHeight
            width: menu.availableWidth
            height: rowHeight
            leftPadding: 34
            rightPadding: 0
            topPadding: 2
            bottomPadding: 2
            contentItem: Item {
                id: line
                implicitHeight: 1
                readonly property point origin: Geometry.screenOrigin(line, menu.contentItem, menu.contentOrigin)
                Rectangle {
                    readonly property real dpr: Screen.devicePixelRatio
                    y: Math.round(line.origin.y * dpr) / dpr - line.origin.y
                    width: line.width
                    height: (Math.round((line.origin.y + line.height) * dpr)
                             - Math.round(line.origin.y * dpr)) / dpr
                    color: Theme.controlFillDisabled
                }
            }
            background: null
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
    background: PopupSurface {
        popup: menu
        initialPosition: menu.openingPosition
        color: Theme.surfacePopup
        outline: Theme.controlBorderDefault
    }
}
