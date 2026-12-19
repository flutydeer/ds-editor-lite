pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

ChoiceControl {
    id: choice
    property bool showIndicator: true
    property alias popupType: choicePopup.popupType
    property real maximumPopupHeight: Math.max(32, (choice.Window.contentItem?.height ?? 0) - height - 24)
    readonly property real spaceForPopup: {
        const content = choice.Window.contentItem
        if (!content)
            return 0
        const y = choice.mapToItem(content, 0, 0).y
        return Math.max(0, y - choicePopup.topMargin,
                        content.height - y - choice.height - choicePopup.bottomMargin)
    }
    implicitWidth: Math.ceil(implicitContentWidth) + 46
    function prewarm(): bool {
        if (!choice.visible || !choice.Window.window || choicePopup.prewarming || choicePopup.prewarmed)
            return false
        const rendered = PopupWindowStyle.warmUpPopup(choicePopup, null)
        choicePopup.prewarmed = rendered
        return rendered
    }
    function prewarmPopups(): bool {
        return prewarm()
    }
    contentItem: ThemedLabel {
        text: choice.displayText
        font: choice.font
        color: choice.foreground
        clip: true
    }
    indicator: EditorIcon {
        visible: choice.showIndicator
        x: choice.width - width - 7
        y: Math.round((choice.height - height) / 2)
        width: 16
        height: 16
        glyph: "chevron_down_16_regular"
        tint: Theme.controlForegroundDefault
    }
    delegate: ChoiceOption {
        id: option
        selector: choice
        height: choice.optionMetrics.rowHeight
        leftPadding: choice.optionMetrics.labelInset
        verticalPadding: 0
        contentItem: Text {
            text: option.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font: option.font
            color: option.foreground
            verticalAlignment: Text.AlignVCenter
        }
    }
    popup: ChoicePopup {
        id: choicePopup
        selector: choice
        readonly property int visibleRows: Math.min(10, choice.count)
        implicitHeight: Math.min(choice.maximumPopupHeight, visibleRows * choice.optionMetrics.rowHeight + 2 * padding)
        margins: 8
        onOpened: {
            contentItem.forceLayout()
            contentItem.positionViewAtBeginning()
            if (choice.highlightedIndex >= 0)
                contentItem.positionViewAtIndex(choice.highlightedIndex, ListView.Contain)
        }
    }
}
