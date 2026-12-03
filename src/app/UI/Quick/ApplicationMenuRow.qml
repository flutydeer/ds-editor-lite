pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Basic.MenuItem {
    id: item
    objectName: "applicationMenuAction"
    required property var menuOwner
    property var entry
    readonly property var modelAction: entry ? entry.command : null
    readonly property bool active: highlighted || hovered
    readonly property color ink: enabled ? menuOwner.strip.ink : menuOwner.strip.disabledInk
    readonly property point rowOrigin: Geometry.screenOrigin(item, menuOwner.contentItem, menuOwner.contentOrigin)
    function imagePosition(left: real, top: real): point {
        const origin = Qt.point(rowOrigin.x + left, rowOrigin.y + top)
        const snap = Geometry.snapOffset(origin, Qt.point(0, 0), Screen.devicePixelRatio)
        return Qt.point(left + snap.x, top + snap.y)
    }
    width: menuOwner.availableWidth
    height: entry ? entry.height : 26
    implicitHeight: height
    text: modelAction ? modelAction.text : ""
    enabled: modelAction ? modelAction.enabled : true
    checkable: modelAction ? modelAction.checkable : false
    checked: modelAction ? modelAction.checked : false
    hoverEnabled: true
    padding: 0
    indicator: null
    arrow: null
    Accessible.name: modelAction ? modelAction.iconText : ""
    onTriggered: {
        if (entry && !entry.children)
            menuOwner.presenter.trigger(modelAction)
    }
    background: ScreenControlShape {
        originRoot: item.menuOwner.contentItem
        rootOrigin: item.menuOwner.contentOrigin
        radius: 4
        fill: item.active && item.enabled ? item.menuOwner.strip.menuHover : "transparent"
    }
    contentItem: Item {
        Image {
            readonly property point position: item.imagePosition(6, Math.floor((parent.height - height) / 2))
            x: position.x
            y: position.y
            width: 16
            height: 16
            source: !item.entry ? "" : item.checked
                ? "image://editor-icons/checkmark_16_filled/16/" + item.ink.toString().slice(1)
                  + "/" + Screen.devicePixelRatio + "/svg" : item.entry.icon
            smooth: false
        }
        ScreenLabel {
            x: item.entry ? item.entry.textInset : 0
            width: Math.max(0, textEnd.x - x - (textEnd.visible ? 8 : 0))
            height: parent.height
            text: item.entry && item.modelAction ? item.modelAction.text.split("\t")[0] : ""
            font: item.entry ? item.entry.font : item.menuOwner.strip.menuFont
            color: item.ink
            originRoot: item.menuOwner.contentItem
            rootOrigin: item.menuOwner.contentOrigin
            backgroundColor: item.active && item.enabled
                ? Qt.tint(item.menuOwner.strip.popupSurface, item.menuOwner.strip.menuHover)
                : item.menuOwner.strip.popupSurface
            mnemonicFlags: Qt.TextShowMnemonic | (item.menuOwner.spec.mnemonics ? 0 : Qt.TextHideMnemonic)
        }
        ScreenLabel {
            id: textEnd
            x: visible && item.entry ? item.entry.shortcutLeft : parent.width - 6
            width: Math.max(0, parent.width - x)
            height: parent.height
            visible: text.length > 0
            text: item.entry ? item.entry.shortcut : ""
            font: item.entry ? item.entry.font : item.menuOwner.strip.menuFont
            color: !item.enabled ? item.ink : item.active ? item.menuOwner.spec.selectedShortcutInk
                                                          : item.menuOwner.spec.shortcutInk
            originRoot: item.menuOwner.contentItem
            rootOrigin: item.menuOwner.contentOrigin
            backgroundColor: item.active && item.enabled
                ? Qt.tint(item.menuOwner.strip.popupSurface, item.menuOwner.strip.menuHover)
                : item.menuOwner.strip.popupSurface
        }
        Image {
            readonly property point position: item.imagePosition(parent.width - width - 7,
                                                                  Math.floor((parent.height - height) / 2))
            x: position.x
            y: position.y
            width: 14
            height: 14
            source: item.entry && item.entry.children
                ? "image://editor-icons/chevron_right_16_regular/14/"
                  + item.ink.toString().slice(1) + "/" + Screen.devicePixelRatio + "/svg" : ""
            smooth: false
        }
    }
}
