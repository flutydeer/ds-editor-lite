pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: form
    required property QtObject controller
    required property var formats
    required property font musicFont
    required property bool nativeBorder
    readonly property var colors: controller.colors
    readonly property color surface: colors["surface.popup"]
    readonly property int edge: nativeBorder ? 12 : 13
    readonly property int innerWidth: width - 2 * edge
    readonly property int entrySpacing: 28
    implicitWidth: Math.max(320, 2 * (edge + Math.max(musical.implicitWidth, elapsed.implicitWidth)) + entrySpacing)
    implicitHeight: formatBar.y + formatBar.height + edge

    function dismissMenu(): bool {
        for (const field of [musical, elapsed]) {
            const menu = field.Basic.ContextMenu.menu
            if (menu && menu.visible) {
                menu.close()
                return true
            }
        }
        return false
    }

    function discardEditing() {
        musical.dirty = false
        elapsed.dirty = false
    }

    Rectangle {
        anchors.fill: parent
        color: form.surface
        border.width: form.nativeBorder ? 0 : 1
        border.color: form.colors["control.border.default"]
    }

    component Caption: ScreenLabel {
        x: form.edge
        width: form.innerWidth
        height: implicitHeight
        color: form.colors["text.secondary"]
        font: Qt.font({family: form.controller.controlFont.family, pixelSize: 12})
        backgroundColor: form.surface
        clipGlyphs: true
        originRoot: form
        rootOrigin: Qt.point(0, 0)
    }

    Caption {
        id: heading
        y: form.edge
        text: qsTranslate("TimecodePopup", "Time")
    }

    component PositionEntry: ThemedTextField {
        id: entry
        required property bool elapsedTime
        readonly property string formatted: elapsedTime ? form.controller.elapsedPosition : form.controller.musicalPosition
        property bool dirty: false
        y: heading.y + heading.height + 8
        implicitWidth: Math.ceil(metrics.advanceWidth(formatted)) + leftPadding + rightPadding + 1
        height: 28
        colors: form.colors
        underlyingColor: form.surface
        originRoot: form
        rootOrigin: Qt.point(0, 0)
        font: form.musicFont
        leftPadding: 9
        rightPadding: 11
        horizontalAlignment: TextInput.AlignHCenter
        color: readout.visible ? "transparent" : form.colors["control.foreground.default"]
        FontMetrics { id: metrics; font: entry.font }
        ScreenLabel {
            id: readout
            x: Math.max(entry.leftPadding, Math.floor((entry.width - Math.round(metrics.advanceWidth(text)) - 1) / 2))
            y: entry.baselineOffset - metrics.ascent
            width: Math.min(implicitWidth, Math.max(0, entry.width - entry.leftPadding - entry.rightPadding))
            height: Math.max(Math.round(metrics.height), Math.ceil(metrics.boundingRect(text).height))
            visible: !entry.activeFocus && !entry.dirty
            text: entry.displayText
            font: entry.font
            color: form.colors["control.foreground.default"]
            backgroundColor: Qt.tint(form.surface, entry.surface)
            originRoot: form
            rootOrigin: Qt.point(0, 0)
        }
        Accessible.name: elapsedTime ? qsTranslate("TimecodePopup", "Minutes Seconds Milliseconds")
                                     : qsTranslate("TimecodePopup", "Bar Beat Tick")
        Binding on text {
            when: !entry.dirty
            value: entry.formatted
            restoreMode: Binding.RestoreNone
        }
        onTextEdited: dirty = true
        function finish() {
            if (!dirty) return
            form.controller.submitPosition(text, elapsedTime)
            dirty = false
        }
        onAccepted: finish()
        onEditingFinished: finish()
    }

    PositionEntry {
        id: musical
        objectName: "edPosition"
        x: form.edge
        width: Math.round((form.innerWidth - form.entrySpacing) / 2)
        elapsedTime: false
        KeyNavigation.tab: elapsed
    }

    ScreenPixmapIcon {
        id: linked
        x: musical.x + musical.width + 6
        y: musical.y + (musical.height - height) / 2
        width: 16
        height: 16
        glyph: "link_16_filled"
        tint: form.colors["text.secondary"]
        originRoot: form
        rootOrigin: Qt.point(0, 0)
    }

    PositionEntry {
        id: elapsed
        objectName: "edPositionTime"
        x: linked.x + linked.width + 6
        width: form.width - form.edge - x
        elapsedTime: true
        KeyNavigation.backtab: musical
        KeyNavigation.tab: formatBar.tabAt(form.controller.formatIndex)
    }

    Caption {
        id: formatCaption
        y: musical.y + musical.height + 8
        text: qsTranslate("TimecodePopup", "Display Mode")
    }

    SegmentedTabs {
        id: formatBar
        objectName: "formatBar"
        x: form.edge
        y: formatCaption.y + formatCaption.height + 8
        width: form.innerWidth
        height: 28
        balanceWidths: true
        tabs: form.formats
        controlFont: form.controller.controlFont
        restFill: form.colors["accent.subtle"]
        hoverFill: form.colors["control.fill.hover"]
        checkedFill: form.colors["selection.fill"]
        ink: form.colors["text.primary"]
        checkedInk: form.colors["text.accent"]
        underlyingColor: form.surface
        windowOrigin: Qt.point(x, y)
        Binding on currentIndex {
            value: form.controller.formatIndex
            restoreMode: Binding.RestoreNone
        }
        onCurrentIndexChanged: form.controller.selectFormat(currentIndex)
    }
}
