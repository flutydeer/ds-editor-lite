pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

FocusScope {
    id: root
    focus: true
    required property var controller
    readonly property font controlFont: ControlStyle.controlFont
    readonly property int rowSpacing: 6
    readonly property int resultHeight: ControlStyle.listItemHeight(controlFont, 0)
    property bool ready: false
    readonly property color ink: Theme.controlForegroundDefault
    FontMetrics { id: resultMetrics; font: root.controlFont }
    function refresh() {
        if (ready)
            controller.search(query.text, exact.checked ? "exact" : part.checked ? "contains" : "starts_with",
                              matchCase.checked, regex.checked)
    }
    Component.onCompleted: ready = true

    component Caption: ThemedLabel {
        font: root.controlFont
        color: root.ink
        elide: Qt.ElideNone
    }
    component Choice: Basic.RadioButton {
        id: choice
        required property string hint
        hoverEnabled: true
        spacing: modes.labelGap
        padding: 0
        readonly property int contentSpan: indicator.width + Math.ceil(implicitContentWidth)
        leftPadding: indicator.width + spacing
        implicitWidth: contentSpan + spacing
        implicitHeight: Math.max(indicator.height, Math.ceil(implicitContentHeight)) + 4
        HoverToolTip { text: choice.hint; pressed: choice.down }
        Accessible.description: hint
        indicator: CheckIndicator {
            radio: true
            checkState: choice.checked ? Qt.Checked : Qt.Unchecked
            hovered: choice.hovered
            down: choice.down
            anchors.verticalCenter: parent.verticalCenter
        }
        contentItem: Caption { text: choice.text }
        onToggled: if (checked) root.refresh()
    }
    component Flag: DialogCheckBox {
        id: flag
        required property string hint
        font: root.controlFont
        HoverToolTip { text: flag.hint; pressed: flag.down }
        Accessible.name: hint
        onToggled: root.refresh()
    }
    component StepButton: Basic.Button {
        id: stepper
        implicitHeight: UiMetrics.controlHeight
        implicitWidth: Math.ceil(implicitContentWidth) + 26
        padding: 0
        hoverEnabled: true
        enabled: root.controller.currentRow >= 0
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        contentItem: Caption {
            text: stepper.text
            horizontalAlignment: Qt.AlignHCenter
            color: stepper.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled
        }
        background: ControlSurface {
            fill: stepper.down ? Theme.controlFillPressed
                : stepper.hovered ? Theme.controlFillHover : Theme.controlFillDefault
            stroke: Theme.controlBorderDefault
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: root.rowSpacing
        RowLayout {
            Layout.fillWidth: true
            spacing: root.rowSpacing
            ThemedTextField {
                id: query
                objectName: "searchQuery"
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                font: root.controlFont
                focus: true
                Accessible.name: qsTranslate("SearchDialog", "Search Lyrics")
                onTextChanged: root.refresh()
            }
            Flag { id: matchCase; objectName: "caseSensitive"; text: "Cc"; hint: qsTranslate("SearchDialog", "Case sensitive") }
            Flag { id: regex; objectName: "regex"; text: ".*"; hint: qsTranslate("SearchDialog", "Regular expression") }
        }
        Flow {
            id: modes
            Layout.fillWidth: true
            spacing: root.rowSpacing
            // Tighten the label gaps first, then wrap whole options.
            readonly property int labelGap: {
                const content = start.contentSpan + exact.contentSpan + part.contentSpan
                const gap = Math.floor((width - content - 2 * spacing) / 3)
                return gap >= 2 ? Math.min(gap, root.rowSpacing) : root.rowSpacing
            }
            Choice {
                id: start
                checked: true
                text: qsTranslate("SearchDialog", "Starts With")
                hint: qsTranslate("SearchDialog", "Search from the beginning of the input text")
            }
            Choice {
                id: exact
                objectName: "exact"
                text: qsTranslate("SearchDialog", "Exact Match")
                hint: qsTranslate("SearchDialog", "Exact match")
            }
            Choice {
                id: part
                objectName: "contains"
                text: qsTranslate("SearchDialog", "Contains")
                hint: qsTranslate("SearchDialog", "Contains the text")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: root.rowSpacing
            Caption {
                Layout.fillWidth: true
                text: root.controller.resultCountText
                wrapMode: Text.WordWrap
            }
            StepButton { objectName: "previous"; text: qsTranslate("SearchDialog", "Previous"); onClicked: root.controller.step(-1) }
            StepButton { objectName: "next"; text: qsTranslate("SearchDialog", "Next"); onClicked: root.controller.step(1) }
        }
        FormScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            minimumContentWidth: root.controller.matches.reduce((width, text) =>
                Math.max(width, Math.ceil(resultMetrics.advanceWidth(text)) + 22), 0)
            ListView {
                id: list
                objectName: "searchResults"
                clip: true
                activeFocusOnTab: true
                boundsBehavior: Flickable.StopAtBounds
                keyNavigationEnabled: false
                flickableDirection: Flickable.AutoFlickIfNeeded
                model: root.controller.matches
                currentIndex: root.controller.currentRow
                Accessible.role: Accessible.List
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
                    width: list.contentWidth
                    height: root.resultHeight
                    leftPadding: 11
                    rightPadding: 8
                    topPadding: 0
                    bottomPadding: 0
                    Accessible.name: modelData
                    Accessible.role: Accessible.ListItem
                    Accessible.selected: ListView.isCurrentItem
                    contentItem: Caption {
                        text: result.modelData
                        elide: Qt.ElideRight
                    }
                    background: Rectangle {
                        radius: UiMetrics.itemRadius
                        color: result.ListView.isCurrentItem ? Theme.selectionInactiveFill
                             : result.hovered ? Theme.controlFillHover : "transparent"
                    }
                    onClicked: { list.forceActiveFocus(Qt.MouseFocusReason); root.controller.selectRow(index) }
                }
            }
        }
    }
}
