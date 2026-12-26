pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQml.Models
import DsEditor.Theme
import DsEditor.Controls

Basic.ComboBox {
    id: choice
    property int excludedIndex: -1
    property string enabledRole
    readonly property var optionMetrics: PopupWindowStyle.choiceMetrics(font)
    readonly property int displayedIndex: navigation.displayedIndex
    readonly property color fill: !enabled ? Theme.controlFillDisabled
                                  : hovered ? Theme.controlFillHover : Theme.controlFillDefault
    readonly property color foreground: enabled ? Theme.controlForegroundDefault
                                                : Theme.controlForegroundDisabled
    implicitHeight: UiMetrics.controlHeight
    hoverEnabled: true
    leftPadding: 9
    rightPadding: 28
    topPadding: 0
    bottomPadding: 0
    Keys.forwardTo: [navigation]
    Keys.onPressed: event => {
        if ((event.key === Qt.Key_F4 && event.modifiers === Qt.NoModifier) ||
            (event.key === Qt.Key_Down && event.modifiers === Qt.AltModifier)) {
            if (!event.isAutoRepeat) {
                if (popup.visible) popup.close()
                else popup.open()
            }
            event.accepted = true
        }
    }
    // The popup lives outside the clipped page. Only scrolling an ancestor dismisses it.
    Instantiator {
        id: ancestors
        readonly property bool watching: choice.popup?.opened ?? false
        active: false
        onWatchingChanged: if (watching) active = true
        model: {
            const views = []
            if (active) {
                for (let item = choice.parent; item; item = item.parent) {
                    if (item instanceof Flickable)
                        views.push(item)
                }
            }
            return views
        }
        delegate: Connections {
            required property Flickable modelData
            target: ancestors.watching ? modelData : null
            function onContentXChanged() { choice.popup.close() }
            function onContentYChanged() { choice.popup.close() }
        }
    }
    ChoiceNavigation {
        id: navigation
        popupVisible: choice.popup?.visible ?? false
        popupContent: choice.popup?.contentItem ?? null
        currentIndex: choice.currentIndex
        highlightedIndex: choice.highlightedIndex
    }
    background: ControlSurface {
        radius: UiMetrics.fieldRadius
        fill: choice.fill
        stroke: choice.visualFocus ? Theme.accentDefault : Theme.controlBorderDefault
    }
}
