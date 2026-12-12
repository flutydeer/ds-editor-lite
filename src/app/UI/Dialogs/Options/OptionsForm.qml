pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Options
import "qrc:/ui" as Controls

FocusScope {
    id: form
    enum Control { Range, Action, Choice, Toggle, File, Paths, Text, Number }
    required property QtObject panel
    required property QtObject controller
    required property var sections
    property real minimumPageWidth: 0
    readonly property int pagePadding: 16
    readonly property int cardPadding: 10
    readonly property int horizontalInsets: 2 * (pagePadding + cardPadding)
    readonly property int labelSpacing: 6
    readonly property real viewportWidth: scroller.width
    property point screenOrigin: Qt.point(0, 0)
    readonly property var settingValues: controller.values
    readonly property var settingChoices: controller.choices
    property string errorText: ""
    property string errorTitle: ""
    property var activeChoice: null
    property Item activePathList: null
    function dismissTransient(): bool {
        if (errorDialog.visible) {
            errorDialog.close()
            return true
        }
        if (activeChoice && activeChoice.popup.visible) {
            activeChoice.popup.close()
            return true
        }
        return activePathList ? activePathList.dismissTransient() : false
    }
    function scrollToTop() {
        scrollBars.stopWheelMotion()
        scroller.contentY = 0
    }
    function revealControl(control) {
        if (!control)
            return
        scrollBars.stopWheelMotion()
        const position = control.mapToItem(scroller.contentItem, 0, 0)
        const y = position.y
        if (y < scroller.contentY + 6)
            scroller.contentY = Math.max(0, y - 6)
        else if (y + control.height > scroller.contentY + scroller.height - 6)
            scroller.contentY = Math.min(Math.max(0, scroller.contentHeight - scroller.height),
                                        y + control.height - scroller.height + 6)
        if (scroller.contentWidth > scroller.width) {
            if (position.x < scroller.contentX + 6)
                scroller.contentX = Math.max(0, position.x - 6)
            else if (position.x + control.width > scroller.contentX + scroller.width - 6)
                scroller.contentX = Math.min(scroller.contentWidth - scroller.width,
                                             position.x + control.width - scroller.width + 6)
        }
    }
    Connections {
        target: form.controller
        function onWriteFailed(title, message, modal) {
            form.errorTitle = title
            form.errorText = message
            if (modal)
                errorDialog.open()
        }
    }
    function labelFont(pixels) {
        return Qt.font({family: panel.controlFont.family, pixelSize: pixels,
                        weight: panel.controlFont.weight, italic: panel.controlFont.italic})
    }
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
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.AutoFlickIfNeeded
        onMovementStarted: scrollBars.stopWheelMotion()
        onVisibleChanged: if (!visible) scrollBars.stopWheelMotion()
        Basic.ScrollBar.horizontal: Controls.ScrollAreaBar {
            id: horizontal
            viewport: scroller
            needed: scroller.contentWidth > scroller.width
            onPressedChanged: if (pressed) scrollBars.stopWheelMotion()
        }
        Column {
            id: sectionsColumn
            x: form.pagePadding
            y: form.pagePadding
            width: Math.max(0, scroller.contentWidth - 2 * form.pagePadding)
            spacing: 12
            Basic.Label {
                objectName: "settingsWriteError"
                visible: form.errorText.length > 0 && !errorDialog.visible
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
                    spacing: 6
                    Item {
                        visible: !!section.modelData.title
                        width: parent.width
                        implicitHeight: Math.max(heading.implicitHeight, sectionHeader.height)
                        Controls.ScreenLabel {
                            id: heading
                            x: form.cardPadding
                            width: Math.max(0, sectionHeader.x - x)
                            height: parent.height
                            text: section.modelData.title || ""
                            font: form.labelFont(15)
                            color: Theme.textSecondary
                            backgroundColor: Theme.surfaceWindow
                            originRoot: form
                            rootOrigin: form.screenOrigin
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
                        implicitHeight: rows.implicitHeight + 10
                        Controls.ScreenControlShape {
                            anchors.fill: parent
                            fill: Theme.surfacePanel
                            radius: 8
                            originRoot: form
                            rootOrigin: form.screenOrigin
                        }
                        Column {
                            id: rows
                            x: form.cardPadding
                            y: 5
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
    OptionPageScrollBars {
        id: scrollBars
        anchors.fill: scroller
        viewport: scroller
        contentHeight: scroller.contentHeight
        contentY: scroller.contentY
        onScrollRequested: offset => scroller.contentY = offset
    }
    Basic.Dialog {
        id: errorDialog
        objectName: "settingsErrorDialog"
        anchors.centerIn: parent
        width: Math.min(400, form.width - 32)
        title: form.errorTitle
        modal: true
        focus: true
        standardButtons: Basic.Dialog.Ok
        palette.window: Theme.surfacePopup
        palette.windowText: Theme.textPrimary
        palette.button: Theme.controlFillDefault
        palette.buttonText: Theme.controlForegroundDefault
        palette.mid: Theme.controlFillPressed
        palette.dark: Theme.controlBorderDefault
        contentItem: Basic.Label {
            text: form.errorText
            wrapMode: Text.Wrap
            color: Theme.textPrimary
        }
        background: Rectangle {
            color: Theme.surfacePopup
            border.color: Theme.controlBorderDefault
            radius: 6
        }
        onClosed: form.errorText = ""
    }
}
