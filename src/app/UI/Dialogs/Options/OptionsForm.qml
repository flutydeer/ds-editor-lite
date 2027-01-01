pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Options
import "qrc:/ui" as Controls
import "qrc:/ui/Viewport.js" as Viewport

FocusScope {
    id: form
    enum Control { Range, Action, Choice, Toggle, File, Paths, Text, Number }
    required property QtObject panel
    required property QtObject controller
    required property var sections
    property real minimumPageWidth: 0
    readonly property int pagePadding: UiMetrics.pagePadding
    readonly property int cardPadding: UiMetrics.cardPadding
    readonly property int horizontalInsets: 2 * (pagePadding + cardPadding)
    readonly property int labelSpacing: UiMetrics.controlSpacing
    readonly property real viewportWidth: scroller.width
    readonly property var settingValues: controller.values
    readonly property var settingChoices: controller.choices
    property string errorText: ""
    property var activeChoice: null
    property Item activePathList: null
    function dismissTransient(): bool {
        if (activeChoice && activeChoice.popup.visible) {
            activeChoice.popup.close()
            return true
        }
        return activePathList ? activePathList.dismissTransient() : false
    }
    function scrollToTop() {
        scrollBars.stop()
        scroller.contentY = 0
    }
    function revealControl(control) {
        if (!control)
            return
        scrollBars.stop()
        Viewport.revealControl(scroller, control, 6)
    }
    function findRow(name) {
        const target = "optionsRow_" + name
        function visit(item) {
            if (!item)
                return null
            if (item.objectName === target)
                return item
            const children = item.children
            for (let index = 0; index < children.length; ++index) {
                const match = visit(children[index])
                if (match)
                    return match
            }
            return null
        }
        const children = sectionsColumn.children
        for (let index = 0; index < children.length; ++index) {
            const match = visit(children[index])
            if (match)
                return match
        }
        return null
    }
    function revealRow(name) {
        const row = form.findRow(name)
        if (!row)
            return false
        scrollBars.stop()
        const position = row.mapToItem(scroller.contentItem, 0, 0)
        const maximum = Math.max(0, scroller.contentHeight - scroller.height)
        const centered = position.y - Math.max(0, (scroller.height - row.height) / 2)
        scroller.contentY = Math.min(maximum, Math.max(0, centered))
        if (typeof row.playHighlight === "function")
            row.playHighlight()
        return true
    }
    Connections {
        target: form.controller
        function onWriteFailed(title, message, modal) {
            form.errorText = modal ? "" : message
        }
    }
    function labelFont(pixels) { return UiMetrics.labelFont(panel.controlFont, pixels) }
    function widestChild(container: Item): real {
        let width = 0
        for (const child of container.children)
            width = Math.max(width, child.minimumWidth ?? 0)
        return width
    }
    Flickable {
        id: scroller
        objectName: "optionsPageViewport"
        anchors.fill: parent
        anchors.bottomMargin: horizontal.gutter
        clip: true
        contentWidth: Math.max(width, form.minimumPageWidth,
                               form.widestChild(sectionsColumn) + 2 * form.pagePadding)
        contentHeight: sectionsColumn.implicitHeight + 2 * form.pagePadding
        flickableDirection: Flickable.AutoFlickIfNeeded
        Basic.ScrollBar.horizontal: Controls.ScrollAreaBar {
            id: horizontal
            viewport: scroller
            needed: scroller.contentWidth > scroller.width
            onPressedChanged: if (pressed) scrollBars.stop()
        }
        Column {
            id: sectionsColumn
            x: form.pagePadding
            y: form.pagePadding
            width: Math.max(0, scroller.contentWidth - 2 * form.pagePadding)
            spacing: UiMetrics.sectionSpacing
            Column {
                width: parent.width
                visible: form.panel.settingsWarning.length > 0
                spacing: UiMetrics.controlSpacing
                Basic.Label {
                    objectName: "settingsFileWarning"
                    text: form.panel.settingsWarning
                    width: parent.width
                    wrapMode: Text.Wrap
                    color: Theme.statusError
                    font: form.panel.controlFont
                }
                Controls.ThemedTextButton {
                    objectName: "revealSettingsFile"
                    text: qsTranslate("AppOptionsDialog", "Show settings file")
                    onClicked: form.panel.revealSettingsFile()
                }
            }
            Basic.Label {
                objectName: "settingsWriteError"
                visible: form.errorText.length > 0
                text: form.errorText
                width: parent.width
                wrapMode: Text.Wrap
                color: Theme.statusError
                Accessible.role: Accessible.AlertMessage
            }
            Repeater {
                model: form.sections
                delegate: Column {
                    id: section
                    required property var modelData
                    readonly property real minimumWidth: 2 * form.cardPadding + Math.max(
                        form.widestChild(rows), heading.implicitWidth + (sectionHeader.item
                            ? form.labelSpacing + sectionHeader.implicitWidth : 0))
                    width: sectionsColumn.width
                    spacing: UiMetrics.controlSpacing
                    Item {
                        visible: !!section.modelData.title
                        width: parent.width
                        implicitHeight: Math.max(heading.implicitHeight, sectionHeader.height)
                        Controls.ThemedLabel {
                            id: heading
                            x: form.cardPadding
                            width: Math.max(0, sectionHeader.x - x)
                            height: parent.height
                            text: section.modelData.title || ""
                            font: form.labelFont(UiMetrics.headingPixels)
                            color: Theme.textSecondary
                        }
                        Loader {
                            id: sectionHeader
                            anchors.right: parent.right
                            anchors.rightMargin: form.cardPadding
                            anchors.verticalCenter: parent.verticalCenter
                            sourceComponent: section.modelData.header || null
                        }
                    }
                    Item {
                        width: parent.width
                        implicitHeight: rows.implicitHeight + form.cardPadding
                        Controls.ControlSurface {
                            anchors.fill: parent
                            fill: Theme.surfacePanel
                            radius: UiMetrics.panelRadius
                        }
                        Column {
                            id: rows
                            x: form.cardPadding
                            y: form.cardPadding / 2
                            width: parent.width - 2 * form.cardPadding
                            Repeater {
                                model: section.modelData.rows
                                delegate: SettingsRow {
                                    settingsForm: form
                                    width: rows.width
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Controls.ScrollableViewport { id: scrollBars; viewport: scroller }
}
