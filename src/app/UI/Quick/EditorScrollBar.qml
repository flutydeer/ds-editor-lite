pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Canvas
import DsEditor.Controls

EditorScrollBarItem {
    id: bar
    property Basic.Menu activeMenu: null
    readonly property bool horizontal: orientation === Qt.Horizontal
    Accessible.role: Accessible.ScrollBar
    Accessible.name: horizontal ? qsTr("Horizontal scroll bar") : qsTr("Vertical scroll bar")
    Rectangle {
        x: bar.handleBounds.x
        y: bar.handleBounds.y
        width: bar.handleBounds.width
        height: bar.handleBounds.height
        radius: bar.handleRadius
        color: bar.handleTint
    }
    onMenuRequested: (position) => {
        if (activeMenu && activeMenu.visible)
            return
        if (!activeMenu)
            activeMenu = menuComponent.createObject(bar)
        if (activeMenu)
            activeMenu.popup(bar, position)
    }

    component Entry: Basic.MenuItem {
        id: entry
        implicitWidth: Math.max(96, contentItem.implicitWidth) + leftPadding + rightPadding
        implicitHeight: ControlStyle.menuRowHeight(font, 0)
        topPadding: 0
        bottomPadding: 0
        leftPadding: 12
        rightPadding: 6
        contentItem: ThemedLabel {
            text: entry.text
            color: Theme.textPrimary
            font: entry.font
        }
        background: ControlSurface {
            radius: 4
            fill: entry.highlighted ? Theme.controlFillHover : "transparent"
        }
    }
    Component {
        id: menuComponent
        Basic.Menu {
            id: menu
            focus: true
            padding: PopupWindowStyle.menuPadding(Theme.surfacePopup)
            spacing: 0
            popupType: Basic.Popup.Window
            implicitWidth: {
                let widest = 0
                for (let index = 0; index < count; ++index) {
                    const item = itemAt(index)
                    if (item)
                        widest = Math.max(widest, item.implicitWidth)
                }
                return widest + leftPadding + rightPadding
            }
            background: PopupSurface {
                popup: menu
                profile: PopupWindowStyle.ScrollMenu
                fallbackRadius: 0
            }
            Entry {
                text: qsTranslate("OverlayScrollBar", "Scroll here")
                onTriggered: bar.scrollToPointer()
            }
            MenuDivider { indented: true }
            Entry {
                text: bar.horizontal ? qsTranslate("OverlayScrollBar", "Left edge")
                                     : qsTranslate("OverlayScrollBar", "Top")
                onTriggered: bar.value = bar.minimumValue
            }
            Entry {
                text: bar.horizontal ? qsTranslate("OverlayScrollBar", "Right edge")
                                     : qsTranslate("OverlayScrollBar", "Bottom")
                onTriggered: bar.value = bar.maximumValue
            }
            MenuDivider { indented: true }
            Entry {
                text: bar.horizontal ? qsTranslate("OverlayScrollBar", "Page left")
                                     : qsTranslate("OverlayScrollBar", "Page up")
                onTriggered: bar.moveByPage(-1)
            }
            Entry {
                text: bar.horizontal ? qsTranslate("OverlayScrollBar", "Page right")
                                     : qsTranslate("OverlayScrollBar", "Page down")
                onTriggered: bar.moveByPage(1)
            }
            MenuDivider { indented: true }
            Entry {
                text: bar.horizontal ? qsTranslate("OverlayScrollBar", "Scroll left")
                                     : qsTranslate("OverlayScrollBar", "Scroll up")
                onTriggered: bar.moveByStep(-1)
            }
            Entry {
                text: bar.horizontal ? qsTranslate("OverlayScrollBar", "Scroll right")
                                     : qsTranslate("OverlayScrollBar", "Scroll down")
                onTriggered: bar.moveByStep(1)
            }
        }
    }
}
