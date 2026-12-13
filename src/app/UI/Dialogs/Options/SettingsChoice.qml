pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Controls.ChoiceControl {
    id: choice
    DialogFocus.tabStop: true
    DialogFocus.popupOpen: popup.visible
    required property Item form
    required property var setting
    objectName: setting.name
    textRole: "text"
    valueRole: "value"
    readonly property var entries: form.settingChoices.get(setting.key) || []
    readonly property var selectedValue: settingValueAt(currentIndex)
    function settingValueAt(index: int): var {
        return index >= 0 && index < entries.length ? entries[index].value : null
    }
    function storedIndex(): int {
        const saved = form.settingValues.get(setting.key)
        return entries.length ? Math.max(0, entries.findIndex(row => row.value === saved)) : -1
    }
    model: entries
    currentIndex: storedIndex()
    implicitWidth: setting.width || Math.max(
        form.controller.choiceWidth(setting.key, entries, font),
        displayLabel.implicitWidth + leftPadding + rightPadding)
    originRoot: form
    rootOrigin: form.screenOrigin
    rightPadding: 29
    font: form.panel.controlFont
    readonly property real minimumWidth: setting.width || leftPadding + rightPadding
                                        + Math.ceil(ellipsis.advanceWidth)
    TextMetrics { id: ellipsis; font: choice.font; text: "\u2026" }
    Accessible.name: setting.label
    Accessible.description: typeof setting.help === "function" ? setting.help() : (setting.help || "")
    onActivated: function(index) {
        form.errorText = ""
        form.controller.commit(setting.key, settingValueAt(index))
        currentIndex = Qt.binding(() => storedIndex())
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(choice)
    contentItem: Item {
        Controls.ScreenLabel {
            id: displayLabel
            anchors.fill: parent
            visible: !choice.setting.editable
            text: choice.displayText
            font: choice.font
            color: choice.foreground
            backgroundColor: Qt.tint(choice.underlyingColor, choice.fill)
            originRoot: choice.form
            rootOrigin: choice.form.screenOrigin
        }
        Basic.TextField {
            id: input
            objectName: choice.objectName + "Edit"
            anchors.fill: parent
            visible: !!choice.setting.editable
            padding: 0
            selectByMouse: true
            renderType: Text.NativeRendering
            font: choice.font
            color: choice.foreground
            selectionColor: Theme.selectionTextFill
            selectedTextColor: Theme.selectionText
            Accessible.name: choice.setting.label
            background: Item {}
            Controls.TextEditContext {
                id: editContext
                editor: input
                onFocusLost: input.editing = false
            }
            property bool editing: false
            Binding on text {
                when: !input.editing
                value: Number(choice.form.settingValues.get(choice.setting.key)).toLocaleString(Qt.locale(), "f", 0)
                restoreMode: Binding.RestoreNone
            }
            onActiveFocusChanged: if (activeFocus) choice.form.revealControl(choice)
            onTextEdited: {
                editing = true
                if (!input.text.length)
                    return
                const parsed = Number.fromLocaleString(Qt.locale(), input.text)
                if (Number.isInteger(parsed) && parsed >= choice.setting.min && parsed <= choice.setting.max)
                    choice.form.controller.commit(choice.setting.key, input.text)
            }
            onEditingFinished: if (!editContext.ownsFocus()) editing = false
            Keys.onDownPressed: choice.popup.open()
        }
    }
    indicator: Image {
        anchors.right: parent.right
        anchors.rightMargin: 7
        anchors.verticalCenter: parent.verticalCenter
        width: 16
        height: 16
        source: Icons.svg("chevron_down_16_regular",
                choice.enabled ? Theme.textSecondary : choice.foreground,
                Screen.devicePixelRatio)
    }
    delegate: Controls.ChoiceOption {
        id: entry
        selector: choice
        implicitHeight: rowLabel.implicitHeight + 8
        leftPadding: 7
        topPadding: 0
        bottomPadding: 0
        Accessible.name: text
        contentItem: Controls.ScreenLabel {
            id: rowLabel
            text: entry.text
            font: choice.font
            color: entry.foreground
            backgroundColor: Qt.tint(Theme.surfacePopup, entry.fill)
            originRoot: entry.Window.contentItem || entry
            rootOrigin: Qt.point(0,0)
        }
    }
    popup: Basic.Popup {
        objectName: choice.objectName + "Popup"
        y: choice.height
        width: choice.width
        padding: 4
        topMargin: 6
        bottomMargin: 6
        height: Math.min(360, Math.max(0, choice.Window.height - topMargin - bottomMargin),
                         items.contentHeight + padding * 2)
        popupType: Basic.Popup.Item
        onAboutToShow: choice.forceActiveFocus(Qt.PopupFocusReason)
        onOpened: choice.form.activeChoice = choice
        onClosed: {
            if (choice.form.activeChoice === choice)
                choice.form.activeChoice = null
        }
        contentItem: Controls.ChoiceList { id: items; selector: choice; highlightMoveDuration: 0 }
        background: Rectangle {
            radius: 6
            color: Theme.surfacePopup
            border.color: Theme.controlBorderDefault
        }
    }
}
