pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Basic.ComboBox {
    id: choice
    readonly property bool settingsTabStop: true
    required property Item form
    required property var setting
    objectName: setting.name
    textRole: "text"
    valueRole: "value"
    readonly property var entries: form.controller.choices[setting.key] || []
    readonly property var selectedValue: currentIndex >= 0 && currentIndex < entries.length ? entries[currentIndex].value : null
    function settingValueAt(index: int): var {
        return index >= 0 && index < entries.length ? entries[index].value : null
    }
    function storedIndex(): int {
        const saved = form.settingValues[setting.key]
        return entries.length ? Math.max(0, entries.findIndex(row => row.value === saved)) : -1
    }
    model: entries
    currentIndex: storedIndex()
    implicitWidth: {
        const currentFont = form.panel.controlFont
        const entries = choice.entries
        return setting.width || Math.max(form.controller.choiceWidth(setting.key),
                                         displayLabel.implicitWidth + leftPadding + rightPadding)
    }
    implicitHeight: 28
    leftPadding: 9
    rightPadding: 29
    font: form.panel.controlFont
    readonly property real minimumWidth: setting.width || leftPadding + rightPadding
                                        + Math.ceil(ellipsis.advanceWidth)
    TextMetrics { id: ellipsis; font: choice.font; text: "\u2026" }
    hoverEnabled: true
    Accessible.name: setting.label
    Accessible.description: typeof setting.help === "function" ? setting.help() : (setting.help || "")
    onActivated: function(index) {
        form.errorText = ""
        form.controller.commit(setting.key, settingValueAt(index))
        currentIndex = Qt.binding(() => storedIndex())
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(choice)
    Keys.forwardTo: [navigation]
    Controls.ChoiceNavigation {
        id: navigation
        popupVisible: choice.popup.visible
        popupContent: items
        currentIndex: choice.currentIndex
        highlightedIndex: choice.highlightedIndex
    }
    readonly property color surface: form.colors[!enabled ? "control.fill.disabled"
                                                 : hovered ? "control.fill.hover" : "control.fill.default"]
    readonly property color foreground: form.colors[enabled ? "control.foreground.default"
                                                              : "control.foreground.disabled"]
    contentItem: Item {
        Controls.ScreenLabel {
            id: displayLabel
            anchors.fill: parent
            visible: !choice.setting.editable
            text: choice.displayText
            font: choice.font
            color: choice.foreground
            backgroundColor: Qt.tint(choice.form.colors["surface.panel"], choice.surface)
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
            selectionColor: choice.form.colors["selection.textFill"]
            selectedTextColor: choice.form.colors["selection.text"]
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
                value: Number(choice.form.settingValues[choice.setting.key]).toLocaleString(Qt.locale(), "f", 0)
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
        source: "image://editor-icons/chevron_down_16_regular/16/" +
                (choice.enabled ? choice.form.colors["text.secondary"] : choice.foreground)
                    .toString().slice(1) + "/" + Screen.devicePixelRatio + "/svg"
    }
    background: Controls.ScreenControlShape {
        originRoot: choice.form
        rootOrigin: choice.form.screenOrigin
        radius: 4
        fill: choice.surface
        stroke: choice.form.colors[choice.visualFocus ? "accent.default" : "control.border.default"]
    }
    delegate: Basic.ItemDelegate {
        id: entry
        required property int index
        required property var modelData
        readonly property bool selected: index === navigation.displayedIndex
        readonly property color fill: selected ? choice.form.colors["selection.fill"]
                                      : enabled && hovered
                                      ? choice.form.colors["control.fill.hover"] : "transparent"
        width: ListView.view ? ListView.view.width : choice.width
        implicitHeight: rowLabel.implicitHeight + 8
        leftPadding: 7
        rightPadding: 7
        topPadding: 0
        bottomPadding: 0
        hoverEnabled: true
        highlighted: choice.highlightedIndex === index
        text: modelData.text
        Accessible.name: text
        contentItem: Controls.ScreenLabel {
            id: rowLabel
            text: entry.text
            font: choice.font
            color: choice.form.colors[entry.selected ? "accent.default" : "text.primary"]
            backgroundColor: Qt.tint(choice.form.colors["surface.popup"], entry.fill)
            originRoot: entry.Window.contentItem || entry
            rootOrigin: Qt.point(0,0)
        }
        background: Rectangle {
            radius: 4
            color: entry.fill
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
        contentItem: ListView {
            id: items
            clip: true
            model: choice.popup.visible ? choice.delegateModel : null
            currentIndex: choice.highlightedIndex
            highlightMoveDuration: 0
            Controls.ViewportOverlayBar {
                viewport: items
                geometryHost: items.parent
                menuColors: choice.form.colors
            }
        }
        background: Rectangle {
            radius: 6
            color: choice.form.colors["surface.popup"]
            border.color: choice.form.colors["control.border.default"]
        }
    }
}
