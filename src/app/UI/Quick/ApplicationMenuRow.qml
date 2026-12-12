pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.MenuItem {
    id: item
    objectName: "applicationMenuAction"
    required property var menuOwner
    property var entry
    readonly property var modelAction: entry ? entry.command : null
    readonly property bool active: highlighted || hovered
    readonly property color ink: enabled ? Theme.textPrimary : Theme.controlForegroundDisabled
    width: menuOwner.availableWidth
    height: entry ? entry.height : 26
    implicitHeight: height
    text: modelAction ? modelAction.text : ""
    enabled: modelAction ? modelAction.enabled : true
    checkable: modelAction ? modelAction.checkable : false
    checked: modelAction ? modelAction.checked : false
    hoverEnabled: !menuOwner.keyboardNavigation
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
        fill: item.active && item.enabled ? Theme.controlFillHover : "transparent"
    }
    contentItem: Item {
        PixelAlignedImage {
            originRoot: item.menuOwner.contentItem
            rootOrigin: item.menuOwner.contentOrigin
            x: 6
            y: Math.floor((parent.height - height) / 2)
            width: 16
            height: 16
            source: !item.entry ? "" : item.checked
                ? Icons.svg("checkmark_16_filled", item.ink, Screen.devicePixelRatio) : item.entry.icon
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
                ? Qt.tint(Theme.surfacePopup, Theme.controlFillHover)
                : Theme.surfacePopup
            mnemonicFlags: Qt.TextShowMnemonic | (item.menuOwner.spec.mnemonics ? 0 : Qt.TextHideMnemonic)
        }
        ScreenLabel {
            id: textEnd
            x: visible && item.entry ? item.entry.shortcutLeft - (item.enabled ? 0 : 1)
                                     : parent.width - 6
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
                ? Qt.tint(Theme.surfacePopup, Theme.controlFillHover)
                : Theme.surfacePopup
        }
        PixelAlignedImage {
            originRoot: item.menuOwner.contentItem
            rootOrigin: item.menuOwner.contentOrigin
            x: parent.width - width - 7
            y: Math.floor((parent.height - height) / 2)
            width: 14
            height: 14
            source: item.entry && item.entry.children
                ? Icons.svg("chevron_right_16_regular", item.ink, Screen.devicePixelRatio, 14) : ""
        }
    }
}
