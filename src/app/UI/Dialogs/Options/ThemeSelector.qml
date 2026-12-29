pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import DsEditor.Options
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Item {
    id: root
    required property Item form
    required property var setting
    objectName: setting.name
    readonly property var previews: form.controller.themePreviews || []
    readonly property string selectedValue: String(form.settingValues.get(Setting.Theme) ?? "")
    implicitWidth: 168 * 2 + 16
    implicitHeight: flow.implicitHeight

    function selectTheme(themeId) {
        form.errorText = ""
        form.controller.commit(Setting.Theme, themeId)
    }

    Flow {
        id: flow
        width: root.width
        spacing: 16
        Repeater {
            model: root.previews
            delegate: Item {
                id: option
                required property var modelData
                readonly property bool selected: modelData.id === root.selectedValue
                width: 168
                height: stack.implicitHeight
                Column {
                    id: stack
                    width: parent.width
                    spacing: 8
                    Basic.Button {
                        id: hit
                        objectName: "appearanceThemeOption_" + option.modelData.id
                        width: 168
                        height: 108
                        leftPadding: 4
                        rightPadding: 4
                        topPadding: 4
                        bottomPadding: 4
                        hoverEnabled: true
                        text: option.modelData.name
                        checked: option.selected
                        DialogFocus.tabStop: true
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: option.modelData.name
                        Accessible.checkable: true
                        Accessible.checked: option.selected
                        onClicked: root.selectTheme(option.modelData.id)
                        contentItem: ThemePreview {
                            objectName: "appearanceThemePreview_" + option.modelData.id
                            colors: option.modelData
                        }
                        background: Rectangle {
                            radius: 12
                            color: "transparent"
                            border.width: 2
                            border.color: option.selected || hit.visualFocus
                                ? Theme.accentDefault
                                : hit.hovered ? Theme.controlBorderHover : "transparent"
                        }
                    }
                    Controls.ThemedLabel {
                        objectName: "appearanceThemeName_" + option.modelData.id
                        width: stack.width
                        horizontalAlignment: Text.AlignHCenter
                        text: option.modelData.name
                        font: root.form.labelFont(UiMetrics.labelPixels)
                        color: option.selected ? Theme.textEmphasis : Theme.textSecondary
                    }
                }
            }
        }
    }
}
