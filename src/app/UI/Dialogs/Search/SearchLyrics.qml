pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

FocusScope {
    id: root
    required property var controller
    required property font controlFont
    required property int rowSpacing
    required property int radioSize
    property bool ready: false
    readonly property var colors: controller.colors
    readonly property color ink: colors["control.foreground.default"]
    readonly property point itemOrigin: Qt.point(0, 0)
    function refresh() {
        if (ready)
            controller.search(query.text, exact.checked ? "exact" : part.checked ? "contains" : "starts_with",
                              matchCase.checked, regex.checked)
    }
    Component.onCompleted: ready = true

    component Caption: ScreenLabel {
        font: root.controlFont
        color: root.ink
        elide: Qt.ElideNone
        backgroundColor: root.colors["surface.input"]
        originRoot: root
        rootOrigin: root.itemOrigin
    }
    component Choice: Basic.RadioButton {
        id: choice
        required property string hint
        hoverEnabled: true
        spacing: 4
        padding: 0
        implicitWidth: indicator.width + spacing + contentItem.implicitWidth
        implicitHeight: Math.max(indicator.height, contentItem.implicitHeight)
        Basic.ToolTip.visible: hovered
        Basic.ToolTip.delay: Qt.styleHints.mousePressAndHoldInterval
        Basic.ToolTip.text: hint
        Accessible.description: hint
        indicator: Image {
            width: root.radioSize
            height: width
            y: Math.round((choice.height - height) / 2)
            smooth: false
            source: "image://lyric-search-radio/" + width + "/" + Screen.devicePixelRatio + "/"
                    + choice.checked + "/" + choice.hovered + "/" + choice.down + "/"
                    + root.ink.toString().slice(1)
        }
        contentItem: Item {
            implicitWidth: label.implicitWidth
            implicitHeight: label.implicitHeight
            Caption { id: label; anchors.fill: parent; text: choice.text }
        }
        leftPadding: root.radioSize + spacing
        onToggled: if (checked) root.refresh()
    }
    component Flag: Basic.CheckBox {
        id: flag
        required property string hint
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        padding: 0
        spacing: 6
        leftPadding: 16 + spacing
        implicitWidth: leftPadding + contentItem.implicitWidth
        implicitHeight: Math.max(16, contentItem.implicitHeight)
        Basic.ToolTip.visible: hovered
        Basic.ToolTip.delay: Qt.styleHints.mousePressAndHoldInterval
        Basic.ToolTip.text: hint
        Accessible.name: hint
        indicator: Rectangle {
            width: 16
            height: 16
            y: Math.round((flag.height - height) / 2)
            radius: 4
            color: root.colors[flag.checked ? "control.fill.checked" : "checkBox.fill.unchecked"]
            Image { anchors.fill: parent; source: "qrc:/svg/checkbox/check-line-padded.svg"; visible: flag.checked }
        }
        contentItem: Caption { text: flag.text }
        onToggled: root.refresh()
    }
    component StepButton: Basic.Button {
        id: stepper
        implicitHeight: 28
        implicitWidth: contentItem.implicitWidth + 26
        padding: 0
        hoverEnabled: true
        enabled: root.controller.currentRow >= 0
        contentItem: Caption {
            text: stepper.text
            horizontalAlignment: Qt.AlignHCenter
            color: root.colors[stepper.enabled ? "control.foreground.default" : "control.foreground.disabled"]
            backgroundColor: stepper.background.color
        }
        background: Rectangle {
            radius: 4
            color: root.colors[stepper.down ? "control.fill.pressed" : stepper.hovered ? "control.fill.hover" : "control.fill.default"]
            border.color: root.colors["control.border.default"]
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: root.rowSpacing
        RowLayout {
            Layout.fillWidth: true
            spacing: root.rowSpacing
            Basic.TextField {
                id: query
                objectName: "searchQuery"
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                font: root.controlFont
                leftPadding: 9
                rightPadding: 9
                topPadding: 0
                bottomPadding: 0
                color: root.ink
                selectionColor: root.colors["selection.textFill"]
                selectedTextColor: root.colors["selection.text"]
                selectByMouse: true
                focus: true
                Accessible.name: qsTranslate("SearchDialog", "Search Lyrics")
                background: Rectangle {
                    radius: 4
                    color: root.colors["control.fill.default"]
                    border.color: root.colors["control.border.default"]
                    Rectangle {
                        x: 2; width: parent.width - 4
                        anchors.bottom: parent.bottom
                        height: query.activeFocus ? 2 : 1
                        color: root.colors[query.activeFocus ? "accent.default" : "border.strong"]
                    }
                }
                onTextChanged: root.refresh()
            }
            Flag { id: matchCase; objectName: "caseSensitive"; text: "Cc"; hint: qsTranslate("SearchDialog", "Case sensitive") }
            Flag { id: regex; objectName: "regex"; text: ".*"; hint: qsTranslate("SearchDialog", "Regular expression") }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: root.rowSpacing
            Choice {
                Layout.fillWidth: true
                checked: true
                text: qsTranslate("SearchDialog", "Starts With")
                hint: qsTranslate("SearchDialog", "Search from the beginning of the input text")
            }
            Choice {
                id: exact
                objectName: "exact"
                Layout.fillWidth: true
                text: qsTranslate("SearchDialog", "Exact Match")
                hint: qsTranslate("SearchDialog", "Exact match")
            }
            Choice {
                id: part
                objectName: "contains"
                Layout.fillWidth: true
                text: qsTranslate("SearchDialog", "Contains")
                hint: qsTranslate("SearchDialog", "Contains the text")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: root.rowSpacing
            Caption { Layout.fillWidth: true; text: root.controller.resultCountText }
            StepButton { objectName: "previous"; text: qsTranslate("SearchDialog", "Previous"); onClicked: root.controller.step(-1) }
            StepButton { objectName: "next"; text: qsTranslate("SearchDialog", "Next"); onClicked: root.controller.step(1) }
        }
        ListView {
            id: list
            objectName: "searchResults"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            model: root.controller.matches
            currentIndex: root.controller.currentRow
            Accessible.role: Accessible.List
            Basic.ScrollBar.vertical: Basic.ScrollBar {}
            Keys.onUpPressed: root.controller.selectRow(currentIndex - 1)
            Keys.onDownPressed: root.controller.selectRow(currentIndex + 1)
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                    root.controller.selectRow(event.key === Qt.Key_Home ? 0 : count - 1)
                    event.accepted = true
                }
            }
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: Basic.ItemDelegate {
                id: result
                required property int index
                required property string modelData
                width: ListView.view.width
                height: 28
                leftPadding: 10
                rightPadding: 8
                topPadding: 0
                bottomPadding: 0
                Accessible.name: modelData
                Accessible.role: Accessible.ListItem
                Accessible.selected: ListView.isCurrentItem
                contentItem: Caption {
                    text: result.modelData
                    elide: Qt.ElideRight
                    backgroundColor: result.ListView.isCurrentItem || result.hovered
                                     ? result.background.color : root.colors["surface.input"]
                }
                background: Rectangle {
                    radius: 6
                    color: result.ListView.isCurrentItem ? root.colors["selection.inactiveFill"]
                         : result.hovered ? root.colors["control.fill.hover"] : "transparent"
                }
                onClicked: { list.forceActiveFocus(Qt.MouseFocusReason); root.controller.selectRow(index) }
            }
        }
    }
}
