pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Options
import "qrc:/ui" as Controls

FocusScope {
    id: form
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
    readonly property var colors: panel.colors
    readonly property var settingValues: controller.values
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
        clip: true
        contentWidth: Math.max(width, form.minimumPageWidth,
                               form.widestChild(sectionsColumn) + 2 * form.pagePadding)
        contentHeight: sectionsColumn.implicitHeight + 2 * form.pagePadding
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.AutoFlickIfNeeded
        onMovementStarted: scrollBars.stopWheelMotion()
        onVisibleChanged: if (!visible) scrollBars.stopWheelMotion()
        Basic.ScrollBar.horizontal: SettingsHorizontalScrollBar {
            parent: form
            anchors.left: scroller.left
            anchors.right: scroller.right
            anchors.rightMargin: scroller.contentHeight > scroller.height ? height : 0
            anchors.bottom: scroller.bottom
            colors: form.colors
            policy: scroller.contentWidth > scroller.width ? Basic.ScrollBar.AlwaysOn
                                                          : Basic.ScrollBar.AlwaysOff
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
                color: form.colors["status.error"]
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
                            color: form.colors["text.secondary"]
                            backgroundColor: form.colors["surface.window"]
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
                            fill: form.colors["surface.panel"]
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
                                delegate: Column {
                                    id: row
                                    required property var modelData
                                    required property int index
                                    readonly property string help: typeof modelData.help === "function" ? modelData.help() : (modelData.help || "")
                                    readonly property bool shown: !modelData.showWhen || modelData.showWhen()
                                    readonly property real labelWidth: modelData.fullWidth || !modelData.label
                                        ? 0 : title.implicitWidth + form.labelSpacing
                                    readonly property real minimumWidth: shown ? labelWidth + control.minimumWidth : 0
                                    visible: shown
                                    width: rows.width
                                    Item {
                                        width: parent.width
                                        visible: row.index > 0
                                        height: visible ? 8 : 0
                                        SettingsStroke {
                                            anchors.fill: parent
                                            form: control.formOwner
                                            kind: SettingsControlStroke.Divider
                                            inactive: form.colors["border.subtle"]
                                        }
                                    }
                                    Item {
                                        width: parent.width
                                        id: entry
                                        implicitHeight: row.modelData.fullWidth ? control.height + 10
                                                        : Math.max(descriptions.naturalHeight, control.height) + 6
                                        Column {
                                            id: descriptions
                                            visible: !row.modelData.fullWidth
                                            width: visible ? Math.max(0, control.x - form.labelSpacing) : 0
                                            readonly property real naturalHeight: title.implicitHeight
                                                + (description.visible ? spacing + description.implicitHeight : 0)
                                            y: !description.visible || row.modelData.topAligned ? 3 : Math.round((parent.height - naturalHeight) / 2)
                                            spacing: 2
                                            Controls.ScreenLabel {
                                                id: title
                                                width: parent.width
                                                height: description.visible ? implicitHeight : entry.height - 6
                                                objectName: row.modelData.name + "Label"
                                                text: row.modelData.label
                                                font: form.labelFont(13)
                                                color: form.colors["text.primary"]
                                                backgroundColor: form.colors["surface.panel"]
                                                originRoot: form
                                                rootOrigin: form.screenOrigin
                                            }
                                            Controls.ScreenLabel {
                                                id: description
                                                visible: !!row.help
                                                width: parent.width
                                                height: implicitHeight
                                                objectName: row.modelData.name + "Description"
                                                text: row.help
                                                wrap: true
                                                font: form.labelFont(12)
                                                color: form.colors["text.secondary"]
                                                backgroundColor: form.colors["surface.panel"]
                                                originRoot: form
                                                rootOrigin: form.screenOrigin
                                            }
                                        }
                                        Loader {
                                            id: control
                                            property var setting: row.modelData
                                            readonly property real minimumWidth: item?.minimumWidth
                                                ?? (setting.component || setting.fullWidth ? 0 : (item?.implicitWidth ?? 0))
                                            width: setting.fullWidth ? entry.width
                                                 : Math.min(implicitWidth, Math.max(0, entry.width - row.labelWidth))
                                            enabled: !setting.enableWhen || setting.enableWhen()
                                            anchors.right: parent.right
                                            y: Math.floor((parent.height - height) / 2)
                                            sourceComponent: setting.component ? setting.component
                                                           : setting.kind === "range" ? range
                                                           : setting.kind === "action" ? action
                                                           : setting.kind === "choice" ? choice
                                                           : setting.kind === "toggle" ? toggle
                                                           : setting.kind === "file" ? file
                                                           : setting.kind === "paths" ? paths : field
                                            Component {
                                                id: range
                                                SettingsRange { form: control.formOwner; setting: control.setting }
                                            }
                                            Component {
                                                id: action
                                                SettingsButton {
                                                    form: control.formOwner
                                                    outlined: false
                                                    objectName: control.setting.name
                                                    text: control.setting.text
                                                    onClicked: form.controller.trigger(control.setting.key)
                                                }
                                            }
                                            Component {
                                                id: file
                                                SettingsFileField { form: control.formOwner; setting: control.setting }
                                            }
                                            Component {
                                                id: paths
                                                SettingsPathList { form: control.formOwner; setting: control.setting }
                                            }
                                            Component {
                                                id: choice
                                                SettingsChoice { form: control.formOwner; setting: control.setting }
                                            }
                                            readonly property Item formOwner: form
                                            Component {
                                                id: toggle
                                                SettingsSwitch { form: control.formOwner; setting: control.setting }
                                            }
                                            Component {
                                                id: field
                                                SettingsTextField { form: control.formOwner; setting: control.setting }
                                            }
                                        }
                                    }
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
        palette.window: form.colors["surface.popup"]
        palette.windowText: form.colors["text.primary"]
        palette.button: form.colors["control.fill.default"]
        palette.buttonText: form.colors["control.foreground.default"]
        palette.mid: form.colors["control.fill.pressed"]
        palette.dark: form.colors["control.border.default"]
        contentItem: Basic.Label {
            text: form.errorText
            wrapMode: Text.Wrap
            color: form.colors["text.primary"]
        }
        background: Rectangle {
            color: form.colors["surface.popup"]
            border.color: form.colors["control.border.default"]
            radius: 6
        }
        onClosed: form.errorText = ""
    }
}
