pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui

ColumnLayout {
    id: panel
    required property Item form
    readonly property QtObject editor: form.editor
    readonly property var colors: form.colors
    property int dragRow: -1
    property int dropRow: -1
    property point dragPoint
    spacing: 4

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
        colors: panel.colors
        originRoot: panel.form
        rootOrigin: panel.form.rootOrigin
        underlyingColor: panel.colors["surface.window"]
        Layout.preferredWidth: 28
        Layout.preferredHeight: 28
        font.family: panel.form.controlFont.family
        font.pixelSize: 16
        font.bold: true
        Accessible.name: hint
        Ui.HoverToolTip { colors: panel.colors; text: tool.hint; pressed: tool.down }
    }

    RowLayout {
        spacing: 4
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

    Ui.ScreenControlShape {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: 4
        originRoot: panel.form
        rootOrigin: panel.form.rootOrigin
        fill: panel.colors["surface.sunken"]
        stroke: list.activeFocus ? panel.colors["control.border.focus"] : panel.colors["border.default"]

        ListView {
            id: list
            objectName: "lyricRuleList"
            anchors.fill: parent
            anchors.margins: 1
            anchors.rightMargin: 1 + scrollBar.gutter
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: false
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            interactive: panel.dragRow < 0
            model: panel.editor.rules
            currentIndex: panel.editor.currentRow
            Accessible.role: Accessible.List
            Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
                id: scrollBar
                viewport: list
                colors: panel.colors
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
            Keys.onPressed: event => {
                const row = panel.editor.currentRow
                if (event.key === Qt.Key_Escape && panel.dragRow >= 0) {
                    panel.finishDrag(false)
                } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down
                           || event.key === Qt.Key_Home || event.key === Qt.Key_End
                           || event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) {
                    if (!count)
                        return
                    const pageSize = Math.max(1, Math.floor(height / 32))
                    const step = event.key === Qt.Key_Up ? -1
                               : event.key === Qt.Key_Down ? 1
                               : event.key === Qt.Key_PageUp ? -pageSize : pageSize
                    const next = event.key === Qt.Key_Home ? 0
                               : event.key === Qt.Key_End ? count - 1
                               : row < 0 ? 0 : Math.max(0, Math.min(row + step, count - 1))
                    if ((event.modifiers & Qt.ControlModifier) && row >= 0)
                        panel.editor.moveRule(row, next)
                    else
                        panel.editor.selectRule(next)
                } else if (event.key === Qt.Key_Space && row >= 0 && currentItem) {
                    panel.editor.setRuleEnabled(row, !currentItem.enabledRule)
                } else {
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
                readonly property color surface: rowHover.hovered ? panel.colors["control.fill.hover"]
                    : selected ? panel.colors["selection.fill"] : panel.colors["surface.sunken"]
                objectName: "lyricRuleRow" + index
                width: list.width
                height: 32
                Accessible.role: Accessible.ListItem
                Accessible.name: ruleName
                Accessible.selected: selected
                Accessible.onPressAction: panel.select(index)

                Ui.ScreenControlShape {
                    anchors.fill: parent
                    originRoot: panel.form
                    rootOrigin: panel.form.rootOrigin
                    radius: 4
                    fill: row.surface
                    stroke: panel.colors["border.subtle"]
                    strokeEdges: Qt.BottomEdge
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
                    Ui.ScreenPixmapIcon {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -1
                        width: 16
                        height: 16
                        glyph: "re_order_dots_vertical_16_regular"
                        tint: panel.colors["icon.primary"]
                        originRoot: panel.form
                        rootOrigin: panel.form.rootOrigin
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
                    width: 16
                    height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -1
                    originRoot: panel.form
                    rootOrigin: panel.form.rootOrigin
                    colors: panel.colors
                    checked: row.enabledRule
                    Accessible.name: row.ruleName
                    onToggled: panel.editor.setRuleEnabled(row.index, checked)
                }
                Ui.ScreenLabel {
                    anchors.left: enabledBox.right
                    anchors.leftMargin: 10
                    anchors.right: lockIcon.visible ? lockIcon.left : parent.right
                    anchors.rightMargin: 4
                    y: -1 / Math.fround(Screen.devicePixelRatio)
                    height: parent.height
                    originRoot: panel.form
                    rootOrigin: panel.form.rootOrigin
                    backgroundColor: row.surface
                    font: panel.form.controlFont
                    color: panel.colors["text.primary"]
                    elide: Qt.ElideRight
                    text: row.ruleName
                }
                Ui.ScreenPixmapIcon {
                    id: lockIcon
                    anchors.right: parent.right
                    anchors.rightMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -1
                    width: 18
                    height: 16
                    visible: row.builtinRule
                    glyph: "lock_closed_16_regular"
                    tint: panel.colors["icon.primary"]
                    originRoot: panel.form
                    rootOrigin: panel.form.rootOrigin
                    Ui.HoverToolTip {
                        colors: panel.colors
                        text: qsTranslate("FillLyric::RuleListPanel", "Built-in rule (read-only)")
                    }
                }
                Rectangle {
                    objectName: "lyricRuleDropIndicator"
                    visible: panel.dragRow >= 0 && panel.dropRow === row.index
                             && panel.dragRow !== row.index
                    y: panel.dragRow < row.index ? parent.height - height : 0
                    width: parent.width
                    height: 2
                    color: panel.colors["accent.default"]
                }
            }
        }
    }
}
