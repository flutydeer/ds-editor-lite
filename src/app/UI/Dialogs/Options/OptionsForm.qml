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
    property point screenOrigin: Qt.point(0, 0)
    readonly property var colors: panel.colors
    property string errorText: ""
    property string errorTitle: ""
    property var activeChoice: null
    function dismissTransient(): bool {
        if (errorDialog.visible) {
            errorDialog.close()
            return true
        }
        if (activeChoice && activeChoice.popup.visible) {
            activeChoice.popup.close()
            return true
        }
        return false
    }
    function revealControl(control) {
        if (!control)
            return
        const y = control.mapToItem(scroller.contentItem, 0, 0).y
        if (y < scroller.contentY + 6)
            scroller.contentY = Math.max(0, y - 6)
        else if (y + control.height > scroller.contentY + scroller.height - 6)
            scroller.contentY = Math.min(Math.max(0, scroller.contentHeight - scroller.height),
                                        y + control.height - scroller.height + 6)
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
    Flickable {
        id: scroller
        objectName: "optionsPageViewport"
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: sectionsColumn.implicitHeight + 32
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        Column {
            id: sectionsColumn
            x: 16
            y: 16
            width: Math.max(0, scroller.width - 32)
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
                    width: sectionsColumn.width
                    spacing: 6
                    Item {
                        visible: !!section.modelData.title
                        width: parent.width
                        implicitHeight: Math.max(heading.implicitHeight, sectionHeader.height)
                        Controls.ScreenLabel {
                            id: heading
                            x: 10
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
                            anchors.rightMargin: 10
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
                            x: 10
                            y: 5
                            width: parent.width - 20
                            Repeater {
                                model: section.modelData.rows
                                delegate: Column {
                                    id: row
                                    required property var modelData
                                    required property int index
                                    readonly property string help: typeof modelData.help === "function" ? modelData.help() : (modelData.help || "")
                                    visible: !modelData.showWhen || modelData.showWhen()
                                    width: rows.width
                                    Item {
                                        width: parent.width
                                        visible: row.index > 0
                                        height: visible ? 8 : 0
                                        Controls.ScreenControlShape {
                                            x: 0
                                            y: (parent.height - height) / 2
                                            width: parent.width
                                            height: 1
                                            radius: 0.5
                                            fill: form.colors["border.subtle"]
                                            originRoot: form
                                            rootOrigin: form.screenOrigin
                                        }
                                    }
                                    Item {
                                        width: parent.width
                                        implicitHeight: Math.max(descriptions.implicitHeight, control.height) + 6
                                        Column {
                                            id: descriptions
                                            visible: !row.modelData.fullWidth
                                            width: visible ? Math.max(0, control.x - 6) : 0
                                            y: Math.round((parent.height - height) / 2)
                                            spacing: 2
                                            Controls.ScreenLabel {
                                                width: parent.width
                                                height: implicitHeight
                                                objectName: row.modelData.name + "Label"
                                                text: row.modelData.label
                                                font: form.labelFont(13)
                                                color: form.colors["text.primary"]
                                                backgroundColor: form.colors["surface.panel"]
                                                originRoot: form
                                                rootOrigin: form.screenOrigin
                                            }
                                            Controls.ScreenLabel {
                                                visible: !!row.help
                                                width: parent.width
                                                height: implicitHeight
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
                                            width: setting.fullWidth ? parent.width : Math.min(implicitWidth, parent.width)
                                            property var setting: row.modelData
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
                                                Basic.Switch {
                                                    id: button
                                                    objectName: control.setting.name
                                                    implicitWidth: 40
                                                    implicitHeight: 28
                                                    padding: 0
                                                    hoverEnabled: true
                                                    checked: Boolean(form.controller.values[control.setting.key])
                                                    Accessible.name: control.setting.label
                                                    Accessible.description: control.setting.help || ""
                                                    onClicked: {
                                                        form.errorText = ""
                                                        form.controller.commit(control.setting.key, checked)
                                                        checked = Qt.binding(() => Boolean(form.controller.values[control.setting.key]))
                                                    }
                                                    onActiveFocusChanged: if (activeFocus) form.revealControl(button)
                                                    indicator: Item {
                                                        width: 40
                                                        height: 28
                                                        Rectangle {
                                                            y: 4
                                                            width: 40
                                                            height: 20
                                                            radius: 10
                                                            color: form.colors[button.checked ? "switch.trackOn" : "switch.trackOff"]
                                                            border.width: button.visualFocus ? 1 : 0
                                                            border.color: form.colors["accent.default"]
                                                        }
                                                        Rectangle {
                                                            y: Math.floor((parent.height - height) / 2)
                                                            x: 10 + 20 * button.visualPosition - width / 2
                                                            width: button.hovered ? 12 : 10
                                                            height: width
                                                            radius: width / 2
                                                            color: form.colors[button.checked ? "switch.thumbOn" : "switch.thumbOff"]
                                                        }
                                                    }
                                                    contentItem: Item {}
                                                    background: Item {}
                                                }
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
        anchors.fill: scroller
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
