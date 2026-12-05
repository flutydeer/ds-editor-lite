pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui
import "qrc:/ui/ScreenGeometry.js" as Geometry

FocusScope {
    id: root
    required property QtObject editor
    required property font controlFont
    property font gridFont: controlFont
    readonly property point rootOrigin: Geometry.screenOrigin(root, root.Window.contentItem, Qt.point(0, 0))
    property bool showControls: false
    property string foldText
    property string countText
    readonly property var colors: editor.colors
    readonly property color surface: colors["surface.window"]
    Rectangle { anchors.fill: parent; color: root.surface }

    component ToolButton: Ui.ThemedTextButton {
        font: root.controlFont
        colors: root.colors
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
        fill: root.colors["surface.input"]
        stroke: root.colors["border.default"]
        Item {
            id: viewport
            objectName: "lyricGridViewport"
            x: 1; y: 1
            width: Math.max(0, parent.width - 2 - bar.width)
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
                readonly property point nominal: Geometry.screenOrigin(viewport, root, root.rootOrigin)
                readonly property point snap: Geometry.snapOffset(nominal, root.rootOrigin, dpr)
                readonly property point paintOffset: Geometry.paintOffset(root.rootOrigin, snap, dpr)
                x: snap.x; y: snap.y
                z: 1
                width: Math.ceil((viewport.width - x) * dpr) / dpr
                height: Math.ceil((viewport.height - y) * dpr) / dpr
                onPaintOffsetChanged: root.editor.setRasterOffset(paintOffset)
            }
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: event => {
                    viewport.forceActiveFocus(Qt.MouseFocusReason)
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
        Basic.ScrollBar {
            id: bar
            anchors.top: viewport.top
            anchors.bottom: viewport.bottom
            anchors.right: parent.right; anchors.rightMargin: 1
            width: 8
            orientation: Qt.Vertical
            policy: Basic.ScrollBar.AsNeeded
            visible: size < 1
            size: root.editor.contentHeight > 0 ? Math.min(1, viewport.height / root.editor.contentHeight) : 1
            position: root.editor.contentHeight > 0 ? root.editor.scrollOffset / root.editor.contentHeight : 0
            onPositionChanged: if (pressed) root.editor.scrollOffset = position * root.editor.contentHeight
            contentItem: Rectangle { radius: width / 2; color: root.colors["border.strong"]; opacity: bar.hovered || bar.pressed ? 0.9 : 0.65 }
            background: null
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
        color: root.colors["text.primary"]; backgroundColor: root.surface
    }
    function openMenu(point) {
        const entries = root.editor.menuAt(point)
        if (entries.length) {
            menu.setEntries(entries)
            menu.popup(viewport, point)
        }
    }
    Ui.QuickActionMenu {
        id: menu
        objectName: "lyricGridMenu"
        colors: root.colors
        controlFont: root.controlFont
        popupType: Basic.Popup.Item
        height: Math.min(implicitHeight, root.height - 8)
    }

    Basic.Popup {
        id: edit
        objectName: "lyricCellEditor"
        parent: viewport
        modal: true
        focus: true
        padding: 0
        closePolicy: Basic.Popup.CloseOnEscape | Basic.Popup.CloseOnPressOutside
        width: Math.min(viewport.width, Math.max(38, measure.advanceWidth(field.text) + 8 * measure.advanceWidth(" ")))
        height: field.implicitHeight
        FontMetrics { id: measure; font: root.gridFont }
        onClosed: { root.editor.cancelEdit(); viewport.forceActiveFocus(Qt.PopupFocusReason) }
        background: null
        contentItem: Ui.ThemedTextField {
            id: field
            objectName: "lyricCellText"
            colors: root.colors; font: root.gridFont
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
        palette.window: root.colors["surface.popup"]
        palette.windowText: root.colors["text.primary"]
        palette.buttonText: root.colors["control.foreground.default"]
        palette.button: root.colors["control.fill.default"]
        contentItem: Column {
            spacing: 8
            Text {
                id: prompt
                font: root.controlFont
                color: root.colors["text.primary"]
                renderType: Text.NativeRendering
            }
            Ui.ThemedTextField {
                id: syllableText
                objectName: "lyricSyllableText"
                width: parent.width
                font: root.controlFont; colors: root.colors
                originRoot: root; rootOrigin: root.rootOrigin
                onAccepted: syllable.accept()
            }
        }
        onAccepted: root.editor.commitEdit(syllableText.text)
        onRejected: root.editor.cancelEdit()
        onClosed: viewport.forceActiveFocus(Qt.PopupFocusReason)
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
            edit.x = Math.max(0, Math.min(bounds.x, viewport.width - edit.width))
            edit.y = bounds.y + (bounds.height - edit.height) / 2
            edit.open()
            field.forceActiveFocus(Qt.PopupFocusReason)
        }
    }
}
