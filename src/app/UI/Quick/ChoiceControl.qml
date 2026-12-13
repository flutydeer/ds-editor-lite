pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Theme

Basic.ComboBox {
    id: choice
    required property Item originRoot
    property point rootOrigin: Qt.point(0, 0)
    property color underlyingColor: Theme.surfacePanel
    property int excludedIndex: -1
    property string enabledRole
    readonly property int displayedIndex: navigation.displayedIndex
    readonly property color fill: !enabled ? Theme.controlFillDisabled
                                  : hovered ? Theme.controlFillHover : Theme.controlFillDefault
    readonly property color foreground: enabled ? Theme.controlForegroundDefault
                                                : Theme.controlForegroundDisabled
    implicitHeight: 28
    hoverEnabled: true
    leftPadding: 9
    rightPadding: 28
    topPadding: 0
    bottomPadding: 0
    Keys.forwardTo: [navigation]
    ChoiceNavigation {
        id: navigation
        popupVisible: choice.popup?.visible ?? false
        popupContent: choice.popup?.contentItem ?? null
        currentIndex: choice.currentIndex
        highlightedIndex: choice.highlightedIndex
    }
    background: ScreenControlShape {
        radius: 4
        fill: choice.fill
        stroke: choice.visualFocus ? Theme.accentDefault : Theme.controlBorderDefault
        originRoot: choice.originRoot
        rootOrigin: choice.rootOrigin
    }
}
