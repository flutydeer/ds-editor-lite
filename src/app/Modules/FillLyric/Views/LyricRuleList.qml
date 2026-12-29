pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui

ColumnLayout {
    id: panel
    required property Item form
    readonly property QtObject editor: form.editor
    property int dragRow: -1
    property int dropRow: -1
    property point dragPoint
    spacing: UiMetrics.tightSpacing

    function select(row) {
        editor.selectRule(row)
        list.forceActiveFocus(Qt.MouseFocusReason)
        list.positionViewAtIndex(row, ListView.Contain)
    }

    function updateDrop() {
        const point = list.mapToItem(list.contentItem, dragPoint)
        const row = list.indexAt(list.width / 2, point.y)
        dropRow = row >= 0 ? row : (point.y < list.originY ? 0 : list.count - 1)
    }

    function finishDrag(commit) {
        const from = dragRow
        const to = dropRow
        dragRow = -1
        dropRow = -1
        if (commit && from >= 0 && list.contains(dragPoint))
            editor.moveRule(from, to)
    }

    onVisibleChanged: if (!visible) finishDrag(false)

    component ToolButton: Ui.ThemedTextButton {
        id: tool
        required property string hint
        Layout.preferredWidth: UiMetrics.controlHeight
        Layout.preferredHeight: UiMetrics.controlHeight
        font.family: panel.form.controlFont.family
        font.pixelSize: UiMetrics.symbolPixels
        font.bold: true
        Accessible.name: hint
        Ui.HoverToolTip { text: tool.hint; pressed: tool.down }
    }

    RowLayout {
        spacing: UiMetrics.tightSpacing
        ToolButton {
            objectName: "addLyricRule"
            text: "+"
            hint: qsTranslate("FillLyric::RuleListPanel", "Add rule")
            onClicked: panel.editor.addRule()
        }
        ToolButton {
            objectName: "removeLyricRule"
            text: "-"
            enabled: panel.editor.canRemove
            hint: qsTranslate("FillLyric::RuleListPanel", "Remove rule")
            onClicked: panel.editor.removeRule()
        }
        Item { Layout.fillWidth: true }
    }

    Ui.ControlSurface {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: UiMetrics.fieldRadius
        fill: Theme.surfaceSunken
        stroke: list.activeFocus ? Theme.controlBorderFocus : Theme.borderDefault

        ListView {
            id: list
            objectName: "lyricRuleList"
            anchors.fill: parent
            anchors.margins: 1
            anchors.rightMargin: 1 + scrollBar.gutter
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: false
            Ui.ScrollGesture { viewport: list }
            flickableDirection: Flickable.VerticalFlick
            interactive: panel.dragRow < 0
            model: panel.editor.rules
            currentIndex: panel.editor.currentRow
            Accessible.role: Accessible.List
            Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
                id: scrollBar
                viewport: list
                needed: list.contentHeight > list.height
            }

            function revealCurrentRule() {
                if (currentIndex >= 0)
                    positionViewAtIndex(currentIndex, ListView.Contain)
            }
            onCurrentIndexChanged: revealCurrentRule()
            onVisibleChanged: if (visible) revealCurrentRule()

            Keys.onShortcutOverride: event => {
                if (event.key === Qt.Key_Escape && panel.dragRow >= 0)
                    event.accepted = true
            }
            Ui.RowNavigation {
                id: navigation
                view: list
                rowHeight: 32
                startAtFirst: true
                onNavigate: (next, modifiers) => {
                    if ((modifiers & Qt.ControlModifier) && currentRow >= 0)
                        panel.editor.moveRule(currentRow, next)
                    else
                        panel.editor.selectRule(next)
                }
            }
            Keys.onPressed: event => {
                const row = panel.editor.currentRow
                if (event.key === Qt.Key_Escape && panel.dragRow >= 0) {
                    panel.finishDrag(false)
                } else if (event.key === Qt.Key_Space && row >= 0 && currentItem) {
                    panel.editor.setRuleEnabled(row, !currentItem.enabledRule)
                } else {
                    navigation.handle(event)
                    return
                }
                event.accepted = true
            }

            Timer {
                interval: 30
                repeat: true
                running: panel.dragRow >= 0 && list.contains(panel.dragPoint)
                         && (panel.dragPoint.y < 24 || panel.dragPoint.y > list.height - 24)
                onTriggered: {
                    const step = panel.dragPoint.y < 24 ? -12 : 12
                    const end = list.originY + Math.max(0, list.contentHeight - list.height)
                    list.contentY = Math.max(list.originY, Math.min(list.contentY + step, end))
                    panel.updateDrop()
                }
            }

            delegate: Item {
                id: row
                required property int index
                required property string ruleName
                required property bool builtinRule
                required property bool enabledRule
                readonly property bool selected: index === panel.editor.currentRow
                readonly property color surface: rowHover.hovered ? Theme.controlFillHover
                    : selected ? Theme.listSelectionFill : Theme.surfaceSunken
                objectName: "lyricRuleRow" + index
                width: list.width
                height: 32
                Accessible.role: Accessible.ListItem
                Accessible.name: ruleName
                Accessible.selected: selected
                Accessible.onPressAction: panel.select(index)

                Ui.ControlSurface {
                    anchors.fill: parent
                    radius: UiMetrics.fieldRadius
                    alignFill: true
                    fill: row.surface
                    PixelAlignedRect {
                        edge: Qt.BottomEdge
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: Theme.borderSubtle
                    }
                }
                HoverHandler { id: rowHover }
                TapHandler {
                    onTapped: point => {
                        if (!enabledBox.contains(row.mapToItem(enabledBox, point.position)))
                            panel.select(row.index)
                    }
                }
                Item {
                    id: grip
                    objectName: "lyricRuleDragHandle"
                    x: 5
                    width: 18
                    height: parent.height
                    Ui.EditorIcon {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -1
                        width: UiMetrics.iconSize
                        height: UiMetrics.iconSize
                        glyph: "re_order_dots_vertical_16_regular"
                        tint: Theme.iconPrimary
                    }
                    HoverHandler { cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor }
                    DragHandler {
                        id: drag
                        target: null
                        dragThreshold: 0
                        grabPermissions: PointerHandler.CanTakeOverFromItems
                        onGrabChanged: (transition, point) => {
                            if (transition === PointerDevice.GrabExclusive) {
                                panel.select(row.index)
                                panel.dragRow = row.index
                                panel.dragPoint = list.mapFromItem(null, point.scenePosition)
                                panel.updateDrop()
                            } else if (transition === PointerDevice.UngrabExclusive) {
                                panel.dragPoint = list.mapFromItem(null, point.scenePosition)
                                panel.updateDrop()
                                panel.finishDrag(true)
                            } else if (transition === PointerDevice.CancelGrabExclusive) {
                                panel.finishDrag(false)
                            }
                        }
                        onTranslationChanged: {
                            if (active && panel.dragRow === row.index) {
                                panel.dragPoint = list.mapFromItem(null, centroid.scenePosition)
                                panel.updateDrop()
                            }
                        }
                    }
                }
                Ui.DialogCheckBox {
                    id: enabledBox
                    objectName: "lyricRuleEnabled"
                    x: 26
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -1
                    checked: row.enabledRule
                    Accessible.name: row.ruleName
                    onToggled: panel.editor.setRuleEnabled(row.index, checked)
                }
                Ui.ThemedLabel {
                    anchors.left: enabledBox.right
                    anchors.leftMargin: 10
                    anchors.right: lockIcon.visible ? lockIcon.left : parent.right
                    anchors.rightMargin: 4
                    y: -1 / Math.fround(Screen.devicePixelRatio)
                    height: parent.height
                    font: panel.form.controlFont
                    color: Theme.textPrimary
                    elide: Qt.ElideRight
                    text: row.ruleName
                }
                Ui.EditorIcon {
                    id: lockIcon
                    anchors.right: parent.right
                    anchors.rightMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -1
                    width: 18
                    height: UiMetrics.iconSize
                    visible: row.builtinRule
                    glyph: "lock_closed_16_regular"
                    tint: Theme.iconPrimary
                    Ui.HoverToolTip {
                        text: qsTranslate("FillLyric::RuleListPanel", "Built-in rule (read-only)")
                    }
                }
                Ui.RowDropIndicator {
                    objectName: "lyricRuleDropIndicator"
                    visible: panel.dragRow >= 0 && panel.dropRow === row.index
                             && panel.dragRow !== row.index
                    boundaryY: panel.dragRow < row.index ? row.height : 0
                    color: Theme.accentDefault
                }
            }
        }
    }
}
