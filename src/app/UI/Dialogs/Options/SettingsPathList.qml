pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Options
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

Item {
    id: control
    required property Item form
    required property var setting
    objectName: setting.name
    implicitWidth: setting.width || 366
    implicitHeight: 192
    readonly property var paths: form.settingValues.get(setting.key) || []
    FontMetrics { id: metrics; font: control.form.panel.controlFont }
    readonly property real widestPath: paths.reduce((width, path) =>
        Math.max(width, Math.ceil(metrics.advanceWidth(path)) + UiMetrics.gripWidth + 50), 0)
    SettingsPathEditor {
        id: session
        page: control.form.controller
        key: control.setting.key
        paths: control.paths
        onCommitting: control.form.errorText = ""
        onSessionChanged: {
            if (editing >= 0 || dragRow >= 0)
                control.form.activePathList = control
            else if (control.form.activePathList === control)
                control.form.activePathList = null
            if (editing >= 0 && editing < list.count) {
                list.currentIndex = editing
                list.positionViewAtIndex(editing, ListView.Contain)
            }
        }
    }

    function dismissTransient(): bool {
        const editor = session.editing === list.count ? list.footerItem?.item
                                                     : list.itemAtIndex(session.editing)?.editor
        if (editor?.editContext?.close())
            return true
        if (session.editing < 0 && session.dragRow < 0)
            return false
        const restoreFocus = session.editing >= 0
        session.cancel()
        if (restoreFocus)
            list.forceActiveFocus()
        return true
    }

    component PathInput: Loader {
        id: input
        required property int rowIndex
        active: session.editing === rowIndex
        onLoaded: {
            if (rowIndex === list.count)
                list.positionViewAtEnd()
            item.forceActiveFocus()
            item.selectAll()
        }
        sourceComponent: SettingsLineEdit {
            id: pathEdit
            focus: true
            objectName: control.setting.name + "Edit"
            text: control.paths[input.rowIndex] || ""
            form: control.form
            onAccepted: {
                session.finishEdit(pathEdit.text)
                list.forceActiveFocus()
            }
            Keys.onEscapePressed: control.dismissTransient()
            function commitOnFocusLoss() {
                if (session.editing === input.rowIndex)
                    session.finishEdit(pathEdit.text)
            }
            onActiveFocusChanged: if (!activeFocus && !editContext.ownsFocus()) commitOnFocusLoss()
            Connections {
                target: pathEdit.editContext
                function onFocusLost() { pathEdit.commitOnFocusLoss() }
            }
        }
    }

    Rectangle {
        width: Math.max(0, control.width - buttons.width - buttons.spacing)
        height: parent.height
        radius: UiMetrics.itemRadius
        color: Theme.controlFillDefault
        ListView {
            id: list
            DialogFocus.tabStop: true
            objectName: control.setting.name + "List"
            anchors.fill: parent
            anchors.margins: 4
            anchors.rightMargin: 4 + verticalBar.gutter
            anchors.bottomMargin: 4 + horizontalBar.gutter
            contentWidth: Math.max(width, control.widestPath)
            clip: true
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.AutoFlickIfNeeded
            model: control.paths.length
            footer: PathInput {
                rowIndex: list.count
                x: UiMetrics.gripWidth
                width: list.contentWidth - x
                height: active ? implicitHeight : 0
            }
            Accessible.role: Accessible.List
            Accessible.name: control.setting.label
            Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
                id: verticalBar
                viewport: list
                needed: list.contentHeight > list.parent.height - 8
                        - (control.widestPath > list.parent.width - 8 ? horizontalBar.extent : 0)
            }
            Basic.ScrollBar.horizontal: Ui.ScrollAreaBar {
                id: horizontalBar
                viewport: list
                needed: control.widestPath > list.width
            }
            function select(row: int, modifiers: int) {
                currentIndex = row
                session.select(row, modifiers)
            }
            Keys.onDeletePressed: session.removeSelection()
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_F2 && currentIndex >= 0) {
                    session.edit(currentIndex)
                    event.accepted = true
                } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                    const row = Math.max(0, Math.min(count - 1, currentIndex + (event.key === Qt.Key_Down ? 1 : -1)))
                    if (row >= 0 && row < count)
                        list.select(row, event.modifiers)
                    event.accepted = true
                }
            }
            TapHandler {
                id: blankTap
                acceptedButtons: Qt.LeftButton
                function isEmptyAt(point) {
                    const position = list.contentItem.mapFromItem(null, point.scenePosition)
                    return list.indexAt(position.x, position.y) < 0
                }
                onTapped: point => {
                    if (session.editing < 0 && isEmptyAt(point) &&
                        !(blankTap.point.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.MetaModifier))) {
                        session.clearSelection()
                    }
                }
                onDoubleTapped: function(point) {
                    if (isEmptyAt(point))
                        session.edit(control.paths.length)
                }
            }
            delegate: Rectangle {
                id: row
                required property int index
                objectName: control.setting.name + "Row" + index
                width: list.contentWidth
                height: Math.max(UiMetrics.controlHeight, pathLabel.implicitHeight + UiMetrics.rowPadding)
                readonly property bool selected: session.selection.includes(index)
                readonly property alias editor: editorLoader.item
                color: "transparent"
                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: UiMetrics.itemRadius
                    color: row.selected ? Theme.selectionFill : rowHover.hovered ? Theme.controlFillHover : "transparent"
                }
                HoverHandler { id: rowHover }
                Accessible.role: Accessible.ListItem
                Accessible.name: control.paths[index] || ""
                Accessible.selected: selected
                Text {
                    id: pathLabel
                    visible: session.editing !== row.index
                    x: grip.width + 11
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 6
                    text: control.paths[row.index] || ""
                    clip: true
                    color: row.selected ? Theme.textAccent : Theme.textPrimary
                    font: control.form.panel.controlFont
                }
                Ui.RowDropIndicator {
                    objectName: control.setting.name + "DropIndicator" + row.index
                    visible: session.dragRow >= 0 && session.dropRow === row.index
                    boundaryY: session.dragRow < row.index ? row.height : 0
                    color: Theme.accentDefault
                }
                TapHandler {
                    id: tap
                    enabled: session.editing !== row.index
                    onTapped: {
                        list.forceActiveFocus(Qt.MouseFocusReason)
                        list.select(row.index, tap.point.modifiers)
                    }
                    onDoubleTapped: session.edit(row.index)
                }
                Item {
                    id: grip
                    objectName: control.setting.name + "Grip" + row.index
                    width: UiMetrics.gripWidth
                    height: parent.height
                    Ui.EditorIcon {
                        anchors.centerIn: parent
                        glyph: "re_order_dots_vertical_16_regular"
                        tint: row.selected ? Theme.textAccent : Theme.textPrimary
                        Accessible.ignored: true
                    }
                    DragHandler {
                        id: drag
                        enabled: session.editing < 0
                        target: null
                        grabPermissions: PointerHandler.CanTakeOverFromItems
                        function updateDrop(scenePosition: point) {
                            const position = list.contentItem.mapFromItem(null, scenePosition)
                            const index = list.indexAt(position.x, position.y)
                            session.updateDrop(index >= 0 ? index : position.y < 0 ? 0 : list.count - 1)
                        }
                        onGrabChanged: (transition, point) => {
                            if (transition === PointerDevice.GrabExclusive) {
                                list.cancelFlick()
                                session.beginDrag(row.index)
                                updateDrop(point.scenePosition)
                            } else if (transition === PointerDevice.UngrabExclusive) {
                                updateDrop(point.scenePosition)
                                session.finishDrag()
                            } else if (transition === PointerDevice.CancelGrabExclusive) {
                                session.cancel()
                            }
                        }
                        onTranslationChanged: if (active) updateDrop(centroid.scenePosition)
                    }
                }
                PathInput {
                    id: editorLoader
                    rowIndex: row.index
                    anchors.left: grip.right
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
        DropArea {
            anchors.fill: parent
            onEntered: drag => drag.accepted = (drag.supportedActions & Qt.CopyAction) && control.form.controller.droppedPaths(control.setting.key, drag.urls).length > 0
            onDropped: function(drop) {
                const paths = control.form.controller.droppedPaths(control.setting.key, drop.urls)
                if ((drop.supportedActions & Qt.CopyAction) && paths.length) {
                    session.append(paths)
                    drop.accept(Qt.CopyAction)
                }
            }
        }
    }
    Column {
        id: buttons
        anchors.right: parent.right
        width: 100
        spacing: UiMetrics.cardPadding
        SettingsButton { objectName: control.setting.name + "Add"; width: parent.width; form: control.form; text: qsTr("&Add"); onClicked: control.form.controller.browse(control.setting.key) }
        SettingsButton { objectName: control.setting.name + "Remove"; width: parent.width; form: control.form; text: qsTr("&Delete"); onClicked: session.removeSelection() }
        SettingsButton { objectName: control.setting.name + "Up"; width: parent.width; form: control.form; text: qsTr("Move &Up"); onClicked: session.moveBy(-1) }
        SettingsButton { objectName: control.setting.name + "Down"; width: parent.width; form: control.form; text: qsTr("Move D&own"); onClicked: session.moveBy(1) }
    }
}
