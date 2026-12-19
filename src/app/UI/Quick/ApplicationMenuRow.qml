pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

MenuEntry {
    id: item
    objectName: "applicationMenuAction"
    required property var menuOwner
    property var entry
    readonly property var modelAction: entry ? entry.command : null
    readonly property bool active: enabled && highlighted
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
    background: ControlSurface {
        radius: UiMetrics.fieldRadius
        fill: item.active ? Theme.controlFillHover : "transparent"
    }
    contentItem: Item {
        EditorIcon {
            x: 6
            y: Math.floor((parent.height - height) / 2)
            glyph: item.checked ? "checkmark_16_filled" : ""
            tint: item.ink
            source: item.entry?.icon ?? ""
        }
        MnemonicLabel {
            x: item.entry ? item.entry.textInset : 0
            width: Math.max(0, textEnd.x - x - (textEnd.visible ? 8 : 0))
            height: parent.height
            sourceText: item.entry && item.modelAction ? item.entry.labelFor(item.text) : ""
            font: item.entry ? item.entry.font : item.menuOwner.strip.menuFont
            color: item.ink
            underline: item.menuOwner.spec.mnemonics
        }
        ThemedLabel {
            id: textEnd
            x: visible && item.entry ? item.entry.shortcutLeft - (item.enabled ? 0 : 1)
                                     : parent.width - 6
            width: Math.max(0, parent.width - x)
            height: parent.height
            visible: text.length > 0
            text: item.entry ? item.entry.shortcut : ""
            font: item.entry ? item.entry.font : item.menuOwner.strip.menuFont
            color: !item.enabled ? item.ink : item.active ? Theme.textPrimary
                                                          : Theme.textSecondary
        }
        EditorIcon {
            x: parent.width - width - 7
            y: Math.floor((parent.height - height) / 2)
            side: 14
            glyph: item.entry?.children ? "chevron_right_16_regular" : ""
            tint: item.ink
        }
    }
}
