pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options
import DsEditor.Theme
import "qrc:/ui" as Controls

Column {
    id: row
    required property var modelData
    required property int index
    required property Item settingsForm
    readonly property string help: typeof modelData.help === "function"
                                  ? modelData.help() : (modelData.help || "")
    readonly property bool shown: !modelData.showWhen || modelData.showWhen()
    readonly property real labelWidth: modelData.fullWidth || !modelData.label
        ? 0 : title.implicitWidth + row.settingsForm.labelSpacing
    readonly property real minimumWidth: shown ? labelWidth + control.minimumWidth : 0
    visible: shown
    Item {
        width: parent.width
        visible: row.index > 0
        height: visible ? 8 : 0
        SettingsStroke {
            anchors.fill: parent
            form: row.settingsForm
            kind: SettingsControlStroke.Divider
            inactive: Theme.borderSubtle
        }
    }
    Item {
        id: entry
        width: parent.width
        implicitHeight: row.modelData.fullWidth ? control.height + 10
                        : Math.max(descriptions.naturalHeight, control.height) + 6
        Column {
            id: descriptions
            visible: !row.modelData.fullWidth
            width: visible ? Math.max(0, control.x - row.settingsForm.labelSpacing) : 0
            readonly property real naturalHeight: title.implicitHeight
                + (description.visible ? spacing + description.implicitHeight : 0)
            y: !description.visible || row.modelData.topAligned
               ? 3 : Math.round((parent.height - naturalHeight) / 2)
            spacing: 2
            Controls.ScreenLabel {
                id: title
                width: parent.width
                height: description.visible ? implicitHeight : entry.height - 6
                objectName: row.modelData.name + "Label"
                text: row.modelData.label
                font: row.settingsForm.labelFont(13)
                color: Theme.textPrimary
                backgroundColor: Theme.surfacePanel
                originRoot: row.settingsForm
                rootOrigin: row.settingsForm.screenOrigin
            }
            Controls.ScreenLabel {
                id: description
                visible: !!row.help
                width: parent.width
                height: implicitHeight
                objectName: row.modelData.name + "Description"
                text: row.help
                wrap: true
                font: row.settingsForm.labelFont(12)
                color: Theme.textSecondary
                backgroundColor: Theme.surfacePanel
                originRoot: row.settingsForm
                rootOrigin: row.settingsForm.screenOrigin
            }
        }
        Loader {
            id: control
            readonly property var setting: row.modelData
            readonly property real minimumWidth: item?.minimumWidth
                ?? (setting.component || setting.fullWidth ? 0 : (item?.implicitWidth ?? 0))
            width: setting.fullWidth ? entry.width
                 : Math.min(implicitWidth, Math.max(0, entry.width - row.labelWidth))
            enabled: !setting.enableWhen || setting.enableWhen()
            anchors.right: parent.right
            y: Math.floor((parent.height - height) / 2)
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
}
