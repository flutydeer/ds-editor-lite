pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

FocusScope {
    id: bar

    required property var tabs
    required property font controlFont
    property point windowOrigin: Qt.point(0, 0)
    property color restFill: palette.button
    property color hoverFill: palette.midlight
    property color checkedFill: palette.highlight
    property color ink: palette.buttonText
    property color checkedInk: palette.highlightedText
    property color underlyingColor: palette.window
    property int currentIndex: -1
    implicitHeight: 38
    property int delegateRevision: 0
    // Supply the natural width immediately, including before the first layout polish.
    implicitWidth: {
        const revision = delegateRevision
        let total = Math.max(0, buttons.count - 1)
        for (let i = 0; i < buttons.count; ++i) {
            const segment = buttons.itemAt(i)
            total += segment ? segment.implicitWidth : 0
        }
        return total
    }

    function tabAt(index: int): Item {
        return buttons.itemAt(index)
    }
    function step(direction: int) {
        if (buttons.count === 0)
            return
        const target = (currentIndex + direction + buttons.count) % buttons.count
        currentIndex = target
        tabAt(target).forceActiveFocus(Qt.TabFocusReason)
    }

    RowLayout {
        anchors.fill: parent
        spacing: 1
        Repeater {
            id: buttons
            model: bar.tabs
            onItemAdded: ++bar.delegateRevision
            onItemRemoved: ++bar.delegateRevision
            Basic.Button {
                id: segment
                required property int index
                required property var model
                readonly property color fill: checked ? bar.checkedFill
                                                      : hovered ? bar.hoverFill : bar.restFill
                text: model.display
                font: bar.controlFont
                checked: index === bar.currentIndex
                focus: checked
                focusPolicy: Qt.TabFocus
                hoverEnabled: true
                padding: 0
                implicitWidth: label.implicitWidth + 24
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: implicitWidth
                Layout.horizontalStretchFactor: 1
                Accessible.role: Accessible.PageTab
                Accessible.name: text
                Accessible.selected: checked
                onClicked: bar.currentIndex = index
                Keys.onLeftPressed: bar.step(-1)
                Keys.onRightPressed: bar.step(1)
                contentItem: ScreenLabel {
                    id: label
                    text: segment.text
                    font: segment.font
                    color: segment.checked ? bar.checkedInk : bar.ink
                    horizontalAlignment: Qt.AlignHCenter
                    originRoot: bar
                    rootOrigin: bar.windowOrigin
                    backgroundColor: Qt.tint(bar.underlyingColor, segment.fill)
                    translucentSurface: true
                }
                background: ScreenControlShape {
                    originRoot: bar
                    rootOrigin: bar.windowOrigin
                    fill: segment.fill
                    radius: segment.index === 0 ? 4 : 1
                    rightRadius: segment.index === buttons.count - 1 ? 4 : 1
                }
            }
        }
    }
}
