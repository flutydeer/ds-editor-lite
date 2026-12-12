pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui
import "qrc:/ui/ScreenGeometry.js" as Geometry

FocusScope {
    id: root
    required property QtObject editor
    readonly property font controlFont: ScreenControlStyle.controlFont
    readonly property font gridFont: editor.gridFont
    readonly property point rootOrigin: Geometry.screenOrigin(root, root.Window.contentItem, Qt.point(0, 0))
    readonly property bool showControls: foldText.length > 0
    readonly property string foldText: editor.foldText
    readonly property string countText: editor.countText
    readonly property color surface: Theme.surfaceWindow
    Rectangle { anchors.fill: parent; color: root.surface }

    component ToolButton: Ui.ThemedTextButton {
        font: root.controlFont
        underlyingColor: root.surface
        originRoot: root
        rootOrigin: root.rootOrigin
    }
    Row {
        id: tools
        visible: root.showControls
        spacing: 6
        ToolButton { objectName: "lyricFoldInput"; text: root.foldText; onClicked: root.editor.foldLeftRequested() }
        ToolButton { objectName: "lyricTest"; text: qsTranslate("FillLyric::LyricPreviewItem", "Test"); onClicked: root.editor.insertTextRequested() }
    }
    Ui.ScreenControlShape {
        id: frame
        anchors.top: parent.top
        anchors.topMargin: root.showControls ? tools.height + 6 : 0
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.showControls ? count.height + 6 : 0
        width: parent.width
        originRoot: root
        rootOrigin: root.rootOrigin
        radius: 6
        fill: Theme.surfaceInput
        stroke: Theme.borderDefault
        Item {
            id: gridViewport
            objectName: "lyricGridViewport"
            x: 1; y: 1
            readonly property real rowLayoutWidth: Math.max(0, frame.width - bar.extent)
            onRowLayoutWidthChanged: root.editor.setRowWidth(rowLayoutWidth)
            Component.onCompleted: root.editor.attachGrid(gridViewport, pixels, rowLayoutWidth, pixels.paintOffset)
            width: Math.max(0, rowLayoutWidth - 2 * x)
            height: Math.max(0, parent.height - 2)
            clip: true
            focus: true
            activeFocusOnTab: true
            Accessible.role: Accessible.Table
            Accessible.name: qsTranslate("LyricInputItem", "Lyric Prev")
            Item {
                id: pixels
                objectName: "lyricGridRaster"
                readonly property real dpr: Math.fround(Screen.devicePixelRatio)
                readonly property point nominal: Geometry.screenOrigin(gridViewport, root, root.rootOrigin)
                readonly property point snap: Geometry.snapOffset(nominal, root.rootOrigin, dpr)
                readonly property point paintOffset: Geometry.paintOffset(root.rootOrigin, snap, dpr)
                x: snap.x; y: snap.y
                z: 1
                width: Math.ceil((gridViewport.width - x) * dpr) / dpr
                height: Math.ceil((gridViewport.height - y) * dpr) / dpr
                onPaintOffsetChanged: root.editor.setRasterOffset(paintOffset)
            }
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: event => {
                    gridViewport.forceActiveFocus(Qt.MouseFocusReason)
                    root.editor.press(Qt.point(event.x, event.y), event.button, event.modifiers)
                }
                onPositionChanged: event => root.editor.movePointer(Qt.point(event.x, event.y), event.buttons, event.modifiers)
                onExited: root.editor.clearHover()
                onReleased: event => {
                    const point = Qt.point(event.x, event.y)
                    root.editor.release(point, event.button, event.modifiers)
                }
                onClicked: event => {
                    if (event.button === Qt.RightButton)
                        Qt.callLater(root.openMenu, Qt.point(event.x, event.y))
                }
                onDoubleClicked: event => {
                    if (event.button === Qt.LeftButton)
                        root.editor.editAt(Qt.point(event.x, event.y))
                }
                onPressAndHold: event => {
                    if (event.source !== Qt.MouseEventNotSynthesized)
                        root.openMenu(Qt.point(event.x, event.y))
                }
            }
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers & Qt.ShiftModifier)) {
                    root.openMenu(root.editor.menuPosition())
                    event.accepted = true
                } else {
                    event.accepted = root.editor.keyPressed(event.key, event.modifiers)
                }
            }
        }
        Ui.ScrollAreaBar {
            id: bar
            viewport: gridViewport
            orientation: Qt.Vertical
            needed: true
            size: root.editor.contentHeight > 0 ? Math.min(1, gridViewport.height / root.editor.contentHeight) : 1
            position: root.editor.contentHeight > 0 ? root.editor.scrollOffset / root.editor.contentHeight : 0
            onPositionChanged: if (pressed) root.editor.scrollOffset = position * root.editor.contentHeight
        }
    }
    Ui.ScreenLabel {
        id: count
        visible: root.showControls
        anchors.right: parent.right; anchors.bottom: parent.bottom
        width: implicitWidth; height: implicitHeight
        originRoot: root; rootOrigin: root.rootOrigin
        text: root.countText
        font: root.controlFont
        color: Theme.textPrimary; backgroundColor: root.surface
    }
    function openMenu(point) {
        const entries = root.editor.menuAt(point)
        if (entries.length) {
            menu.setEntries(entries)
            menu.popup(gridViewport, point)
        }
    }
    Ui.QuickActionMenu {
        id: menu
        objectName: "lyricGridMenu"
        controlFont: root.controlFont
        popupType: Basic.Popup.Item
        height: Math.min(implicitHeight, root.height - 8)
    }

    Basic.Popup {
        id: edit
        objectName: "lyricCellEditor"
        parent: gridViewport
        modal: true
        focus: true
        padding: 0
        closePolicy: Basic.Popup.CloseOnEscape | Basic.Popup.CloseOnPressOutside
        width: Math.min(gridViewport.width, Math.max(38, measure.advanceWidth(field.text) + 8 * measure.advanceWidth(" ")))
        height: field.implicitHeight
        FontMetrics { id: measure; font: root.gridFont }
        onClosed: { root.editor.cancelEdit(); gridViewport.forceActiveFocus(Qt.PopupFocusReason) }
        background: null
        contentItem: Ui.ThemedTextField {
            id: field
            objectName: "lyricCellText"
            font: root.gridFont
            originRoot: root; rootOrigin: root.rootOrigin
            onAccepted: { root.editor.commitEdit(text); edit.close() }
        }
    }
    Basic.Dialog {
        id: syllable
        objectName: "lyricSyllableDialog"
        parent: root
        x: Math.max(0, (root.width - width) / 2)
        y: Math.max(0, (root.height - height) / 2)
        width: Math.min(root.width, Math.max(240, prompt.implicitWidth + 36))
        modal: true; focus: true
        closePolicy: Basic.Popup.CloseOnEscape
        standardButtons: Basic.Dialog.Ok | Basic.Dialog.Cancel
        palette.window: Theme.surfacePopup
        palette.windowText: Theme.textPrimary
        palette.buttonText: Theme.controlForegroundDefault
        palette.button: Theme.controlFillDefault
        contentItem: Column {
            spacing: 8
            Text {
                id: prompt
                font: root.controlFont
                color: Theme.textPrimary
                renderType: Text.NativeRendering
            }
            Ui.ThemedTextField {
                id: syllableText
                objectName: "lyricSyllableText"
                width: parent.width
                font: root.controlFont
                originRoot: root; rootOrigin: root.rootOrigin
                onAccepted: syllable.accept()
            }
        }
        onAccepted: root.editor.commitEdit(syllableText.text)
        onRejected: root.editor.cancelEdit()
        onClosed: gridViewport.forceActiveFocus(Qt.PopupFocusReason)
    }
    Connections {
        target: root.editor
        function onSyllableRequested(title, label) {
            syllable.title = title
            prompt.text = label
            syllableText.clear()
            Qt.callLater(function() { syllable.open(); syllableText.forceActiveFocus(Qt.PopupFocusReason) })
        }
        function onEditRequested(bounds, text) {
            field.text = text
            edit.x = Math.max(0, Math.min(bounds.x, gridViewport.width - edit.width))
            edit.y = bounds.y + (bounds.height - edit.height) / 2
            edit.open()
            field.forceActiveFocus(Qt.PopupFocusReason)
        }
    }
}
