pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Canvas

EditorScrollBarItem {
    id: bar
    property var menuColors: ({})
    property Basic.Menu activeMenu: null
    readonly property bool horizontal: orientation === Qt.Horizontal
    Accessible.role: Accessible.ScrollBar
    Accessible.name: horizontal ? qsTr("Horizontal scroll bar") : qsTr("Vertical scroll bar")
    onMenuColorsChanged: {
        if (activeMenu && activeMenu.opened)
            styleMenuWindow(activeMenu.contentItem)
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
        implicitHeight: bar.menuTextHeight(font) + 10
        topPadding: 0
        bottomPadding: 0
        leftPadding: 12
        rightPadding: 6
        contentItem: ScreenLabel {
            text: entry.text
            color: bar.menuColors["text.primary"]
            font: entry.font
            backgroundColor: entry.highlighted ? Qt.tint(bar.menuColors["surface.popup"],
                                                         bar.menuColors["control.fill.hover"])
                                               : bar.menuColors["surface.popup"]
            originRoot: entry.Window.contentItem || entry
            rootOrigin: Qt.point(0, 0)
        }
        background: ScreenControlShape {
            originRoot: entry.Window.contentItem || entry
            rootOrigin: Qt.point(0, 0)
            radius: 4
            fill: entry.highlighted ? bar.menuColors["control.fill.hover"] : "transparent"
        }
    }
    component Divider: Basic.MenuSeparator {
        leftPadding: 34
        rightPadding: 0
        topPadding: 2
        bottomPadding: 2
        contentItem: Rectangle {
            implicitHeight: 1
            color: bar.menuColors["control.fill.disabled"]
        }
    }
    Component {
        id: menuComponent
        Basic.Menu {
            focus: true
            padding: bar.nativeMenuFrame ? 6 : 7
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
            onOpened: bar.styleMenuWindow(contentItem)
            background: Rectangle {
                color: bar.menuColors["surface.popup"]
                border.color: bar.menuColors["control.border.default"]
                border.width: bar.nativeMenuFrame ? 0 : 1
            }
            Entry {
                text: qsTranslate("OverlayScrollBar", "Scroll here")
                onTriggered: bar.scrollToPointer()
            }
            Divider {}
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
            Divider {}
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
            Divider {}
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
