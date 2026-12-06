pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "ScreenGeometry.js" as Geometry

FocusScope {
    id: bar

    required property var tabs
    required property font controlFont
    property point windowOrigin: Qt.point(0, 0)
    property color restFill
    property color hoverFill
    property color checkedFill
    property color ink
    property color checkedInk
    property color underlyingColor
    property bool balanceWidths: false
    readonly property var balancedWidths: {
        const revision = delegateRevision
        if (!balanceWidths || !buttons.count || width < implicitWidth) return []
        let remaining = width - (buttons.count - 1) * row.spacing
        const natural = []
        for (let i = 0; i < buttons.count; ++i) {
            const tab = buttons.itemAt(i)
            if (!tab) return []
            natural.push(tab.implicitWidth)
        }
        // Round cumulative edges so the gaps keep their width. If a label does not fit
        // its share, reserve its natural width and redistribute the remaining pixels.
        const widths = []
        const fixed = []
        let unassigned = natural.length
        while (unassigned > 0) {
            const count = unassigned
            const share = remaining / count
            let position = 0
            let edge = 0
            for (let i = 0; i < natural.length; ++i) {
                if (fixed[i]) continue
                const nextEdge = Math.round(++position * share)
                widths[i] = nextEdge - edge
                edge = nextEdge
                if (widths[i] < natural[i]) {
                    widths[i] = natural[i]
                    fixed[i] = true
                    remaining -= widths[i]
                    --unassigned
                }
            }
            if (unassigned === count) break
        }
        return widths
    }
    property int currentIndex: -1
    implicitHeight: 38
    property int delegateRevision: 0
    // Supply the natural width immediately, including before the first layout polish.
    implicitWidth: {
        const revision = delegateRevision
        let total = Math.max(0, buttons.count - 1) * row.spacing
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
        id: row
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
                readonly property int balancedWidth: bar.balancedWidths[index] ?? 0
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
                Layout.minimumWidth: balancedWidth
                Layout.preferredWidth: balancedWidth || implicitWidth
                Layout.maximumWidth: balancedWidth || Number.POSITIVE_INFINITY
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
                    originRoot: Window.window ? Window.window.contentItem : null
                    rootOrigin: Geometry.originOffset(bar, bar.windowOrigin)
                    alignToScenePixelCenters: true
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
