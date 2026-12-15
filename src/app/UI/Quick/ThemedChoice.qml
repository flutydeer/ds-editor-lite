pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

ChoiceControl {
    id: choice
    property bool showIndicator: true
    property alias popupType: choicePopup.popupType
    readonly property var optionMetrics: PopupWindowStyle.choiceMetrics(font, displayText)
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
    implicitContentWidthPolicy: Basic.ComboBox.WidestTextWhenCompleted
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
        contentItem: Text {
            text: option.text
            font: option.font
            color: option.foreground
            verticalAlignment: Text.AlignVCenter
        }
    }
    popup: Basic.Popup {
        id: choicePopup
        y: choice.height
        implicitWidth: choice.width
        width: implicitWidth
        readonly property int visibleRows: choice.optionMetrics.menuStyle ? choice.count : Math.min(10, choice.count)
        implicitHeight: Math.min(choice.maximumPopupHeight, visibleRows * choice.optionMetrics.rowHeight + 2 * padding)
        height: implicitHeight
        padding: 4
        margins: 8
        function placement(): point {
            const point = PopupWindowStyle.below(choice, Qt.size(width, height))
            return Qt.point(point.x, point.y + (point.y >= choice.height ? -1 : 1))
        }
        onAboutToShow: if (popupType === Basic.Popup.Window) {
            const point = placement()
            x = point.x
            y = point.y
        }
        onOpened: {
            contentItem.forceLayout()
            if (!choice.optionMetrics.menuStyle)
                contentItem.positionViewAtBeginning()
            if (choice.highlightedIndex >= 0)
                contentItem.positionViewAtIndex(choice.highlightedIndex, ListView.Contain)
        }
        background: PopupSurface {
            popup: choicePopup
            initialPosition: Window.window && choicePopup.popupType === Basic.Popup.Window
                           ? choice.mapToGlobal(choicePopup.placement()) : null
            color: Theme.surfacePopup
            outline: Theme.controlBorderDefault
        }
        contentItem: ChoiceList { selector: choice; highlightMoveDuration: 0 }
    }
}
