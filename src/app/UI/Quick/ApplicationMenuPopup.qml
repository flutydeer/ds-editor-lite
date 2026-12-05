pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "MenuContents.js" as MenuContents
import "ScreenGeometry.js" as Geometry

Basic.Menu {
    id: menu
    required property Item strip
    required property QtObject presenter
    required property QtObject sourceMenu
    property bool topLevel: false
    property bool prepared: false
    property bool selectFirst: false
    property var spec: ({})
    readonly property point contentOrigin: Qt.point(leftPadding, topPadding)
    popupType: Basic.Popup.Window
    cascade: true
    modal: true
    dim: false
    focus: true
    margins: 0
    leftPadding: spec.left ?? 0
    rightPadding: spec.right ?? 0
    topPadding: spec.top ?? 0
    bottomPadding: spec.bottom ?? 0
    width: Math.max(1, spec.width ?? 1)
    height: Math.max(1, Math.min(Screen.desktopAvailableHeight, spec.height ?? 1))
    delegate: ApplicationMenuRow { menuOwner: menu }

    function rebuild() {
        spec = presenter.prepare(sourceMenu)
        MenuContents.replace(menu, spec.rows ?? [], createRow, createSubmenu,
                             (item, row) => { item.entry = row })
        prepared = true
    }
    function switchTo(source: QtObject, anchor: Item, keyboard: bool) {
        for (let i = 0; i < count; ++i) {
            const nested = itemAt(i).subMenu
            if (nested && nested.visible)
                nested.close()
        }
        presenter.dismissed(sourceMenu, contentItem, false)
        sourceMenu = source
        title = anchor.text
        selectFirst = keyboard
        rebuild()
        currentIndex = -1
        popup(anchor, Qt.point(0, anchor.height))
        // The popup owns key handling when there is no highlighted row.
        contentItem.parent.forceActiveFocus(Qt.PopupFocusReason)
        presenter.presented(sourceMenu, contentItem)
        if (keyboard)
            firstEnabled()
    }
    function createRow(row) {
        return row.separator
            ? separatorComponent.createObject(menu.contentItem, { rowHeight: row.height })
            : rowComponent.createObject(menu.contentItem, { entry: row })
    }
    function createSubmenu(row) {
        const component = Qt.createComponent("ApplicationMenuPopup.qml")
        return component.createObject(menu, {
            strip: strip, presenter: presenter, sourceMenu: row.children, title: row.label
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
        if (selectFirst)
            firstEnabled()
    }
    onClosed: {
        presenter.dismissed(sourceMenu, contentItem)
        prepared = false
        if (topLevel) {
            strip.finishedMenu(menu)
            destroy()
        }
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
                    color: menu.strip.separatorColor
                }
            }
            background: null
        }
    }
    contentItem: ListView {
        id: options
        Window.onWindowChanged: {
            if (menu.strip && menu.strip.nativePopupFrame)
                menu.presenter.prepareOpaqueSurface(options, menu.strip.popupSurface)
        }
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
    background: Rectangle {
        radius: menu.strip.nativePopupFrame ? 0 : 6
        color: menu.strip.popupSurface
        border.width: menu.strip.nativePopupFrame ? 0 : 1
        border.color: menu.strip.popupBorder
    }
}
