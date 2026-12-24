pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Controls

Column {
    id: row
    required property var modelData
    required property int index
    required property Item settingsForm
    objectName: "optionsRow_" + (modelData.name || "")
    readonly property bool highlighted: flashAnimation.running
    function playHighlight() { flashAnimation.restart() }
    readonly property string help: typeof modelData.help === "function"
                                  ? modelData.help() : (modelData.help || "")
    readonly property bool shown: !modelData.showWhen || modelData.showWhen()
    readonly property bool block: modelData.block === true
    readonly property bool hasRestart: Boolean(modelData.restart)
    readonly property real labelWidth: modelData.fullWidth || row.block || !modelData.label
        ? 0 : title.implicitWidth
              + (restartBadge.visible ? restartBadge.width + row.settingsForm.labelSpacing : 0)
              + row.settingsForm.labelSpacing
    readonly property real minimumWidth: shown ? labelWidth + control.minimumWidth : 0
    visible: shown
    Controls.FormDivider {
        visible: row.index > 0
    }
    Item {
        id: entry
        width: parent.width
        implicitHeight: row.block ? descriptions.naturalHeight + row.settingsForm.labelSpacing
                                      + control.height + 8
                        : row.modelData.fullWidth ? control.height + 10
                        : Math.max(descriptions.naturalHeight, control.height,
                                   row.hasRestart ? restartBadge.height : 0) + 6
        Rectangle {
            id: highlight
            anchors.fill: parent
            color: Theme.accentSubtle
            opacity: 0
            radius: UiMetrics.itemRadius
        }
        Column {
            id: descriptions
            visible: !row.modelData.fullWidth || row.block
            width: visible ? (row.block ? entry.width
                                        : Math.max(0, control.x - row.settingsForm.labelSpacing)) : 0
            readonly property real titleHeight: description.visible
                ? Math.max(title.implicitHeight, restartBadge.visible ? restartBadge.height : 0)
                : title.implicitHeight
            readonly property real naturalHeight: titleHeight
                + (description.visible ? spacing + description.implicitHeight : 0)
            y: row.block || !description.visible || row.modelData.topAligned
               ? 3 : Math.round((parent.height - naturalHeight) / 2)
            spacing: 2
            Item {
                id: titleLine
                width: parent.width
                height: description.visible ? descriptions.titleHeight : entry.height - 6
                Controls.ThemedLabel {
                    id: title
                    width: Math.min(implicitWidth,
                                    Math.max(0, titleLine.width
                                        - (restartBadge.visible ? restartBadge.width
                                                                + row.settingsForm.labelSpacing : 0)))
                    height: parent.height
                    objectName: row.modelData.name + "Label"
                    text: row.modelData.label
                    elide: Text.ElideRight
                    font: row.settingsForm.labelFont(UiMetrics.labelPixels)
                    color: Theme.textPrimary
                }
                Rectangle {
                    id: restartBadge
                    visible: row.hasRestart
                    x: title.width + row.settingsForm.labelSpacing
                    y: Math.round((parent.height - height) / 2)
                    width: visible ? badgeLabel.implicitWidth + 16 : 0
                    height: visible ? badgeLabel.implicitHeight + 4 : 0
                    radius: height / 2
                    color: Theme.surfaceRaised
                    Controls.ThemedLabel {
                        id: badgeLabel
                        objectName: "optionsRestartTag"
                        anchors.centerIn: parent
                        text: qsTr("Takes effect after restart")
                        font: row.settingsForm.labelFont(UiMetrics.unitPixels)
                        color: Theme.textSecondary
                    }
                }
            }
            Controls.ThemedLabel {
                id: description
                visible: !!row.help
                width: parent.width
                height: implicitHeight
                objectName: row.modelData.name + "Description"
                text: row.help
                wrapMode: Text.WordWrap
                font: row.settingsForm.labelFont(UiMetrics.captionPixels)
                color: Theme.textSecondary
            }
        }
        Loader {
            id: control
            readonly property var setting: row.modelData
            readonly property real minimumWidth: item?.minimumWidth
                ?? (setting.component || setting.fullWidth || row.block
                    ? 0 : (item?.implicitWidth ?? 0))
            width: setting.fullWidth || row.block ? entry.width
                 : Math.min(implicitWidth, Math.max(0, entry.width - row.labelWidth))
            enabled: !setting.enableWhen || setting.enableWhen()
            anchors.right: parent.right
            y: row.block ? Math.round(descriptions.y + descriptions.naturalHeight
                                      + row.settingsForm.labelSpacing)
                         : Math.floor((parent.height - height) / 2)
            sourceComponent: {
                if (setting.component)
                    return setting.component
                switch (setting.kind) {
                case OptionsForm.Range: return range
                case OptionsForm.Action: return action
                case OptionsForm.Choice: return choice
                case OptionsForm.Toggle: return toggle
                case OptionsForm.File: return file
                case OptionsForm.Paths: return paths
                default: return field
                }
            }
            Component {
                id: range
                SettingsRange { form: row.settingsForm; setting: control.setting }
            }
            Component {
                id: action
                SettingsButton {
                    form: row.settingsForm
                    outlined: false
                    objectName: control.setting.name
                    text: control.setting.text
                    onClicked: form.controller.trigger(control.setting.key)
                }
            }
            Component {
                id: file
                SettingsFileField { form: row.settingsForm; setting: control.setting }
            }
            Component {
                id: paths
                SettingsPathList { form: row.settingsForm; setting: control.setting }
            }
            Component {
                id: choice
                SettingsChoice { form: row.settingsForm; setting: control.setting }
            }
            Component {
                id: toggle
                SettingsSwitch {
                    form: row.settingsForm
                    setting: control.setting
                    saved: Boolean(form.settingValues.get(setting.key))
                    onChangeRequested: value => form.controller.commit(setting.key, value)
                }
            }
            Component {
                id: field
                SettingsTextField { form: row.settingsForm; setting: control.setting }
            }
        }
    }
    SequentialAnimation {
        id: flashAnimation
        NumberAnimation { target: highlight; property: "opacity"; to: 1; duration: 120 }
        PauseAnimation { duration: 1400 }
        NumberAnimation { target: highlight; property: "opacity"; to: 0; duration: 600 }
    }
}
