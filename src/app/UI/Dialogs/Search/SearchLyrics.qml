pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/ScreenGeometry.js" as Geometry
import DsEditor.Theme
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

FocusScope {
    id: root
    focus: true
    required property var controller
    readonly property font controlFont: ScreenControlStyle.controlFont
    required property int rowSpacing
    required property int radioSize
    required property int radioSpacing
    required property int radioTextMargin
    required property int radioHeight
    required property int resultHeight
    property bool ready: false
    readonly property color ink: Theme.controlForegroundDefault
    FontMetrics { id: resultMetrics; font: root.controlFont }
    readonly property point rootOrigin: Geometry.sceneOrigin(root)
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
        backgroundColor: Theme.surfaceWindow
        originRoot: root
        rootOrigin: root.rootOrigin
    }
    component Choice: Basic.RadioButton {
        id: choice
        required property string hint
        hoverEnabled: true
        spacing: root.radioSpacing - 1
        padding: 0
        implicitWidth: root.radioTextMargin + contentItem.implicitWidth
        implicitHeight: root.radioHeight
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.maximumWidth: implicitWidth
        HoverToolTip { text: choice.hint; pressed: choice.down }
        Accessible.description: hint
        indicator: PixelAlignedImage {
            width: root.radioSize
            height: width
            y: Math.floor((choice.height - height) / 2)
            originRoot: root
            rootOrigin: root.rootOrigin
            source: "image://lyric-search-radio/" + width + "/" + Screen.devicePixelRatio + "/"
                    + choice.checked + "/" + choice.hovered + "/" + choice.down + "/"
                    + root.ink.toString().slice(1)
        }
        contentItem: Item {
            implicitWidth: label.implicitWidth
            implicitHeight: label.implicitHeight
            Caption { id: label; anchors.fill: parent; text: choice.text; clipGlyphs: true }
        }
        leftPadding: root.radioSize + spacing
        onToggled: if (checked) root.refresh()
    }
    component Flag: DialogCheckBox {
        id: flag
        required property string hint
        originRoot: root
        rootOrigin: root.rootOrigin
        font: root.controlFont
        HoverToolTip { text: flag.hint; pressed: flag.down }
        Accessible.name: hint
        onToggled: root.refresh()
    }
    component StepButton: Basic.Button {
        id: stepper
        implicitHeight: 28
        implicitWidth: contentItem.implicitWidth + 26
        padding: 0
        hoverEnabled: true
        enabled: root.controller.currentRow >= 0
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        contentItem: Caption {
            text: stepper.text
            horizontalAlignment: Qt.AlignHCenter
            color: stepper.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled
            backgroundColor: Qt.tint(Theme.surfaceWindow, stepper.background.color)
        }
        background: Rectangle {
            radius: 4
            color: stepper.down ? Theme.controlFillPressed : stepper.hovered ? Theme.controlFillHover : Theme.controlFillDefault
            border.color: Theme.controlBorderDefault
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
                leftPadding: 11
                rightPadding: 9
                topPadding: 0
                bottomPadding: 0
                color: root.ink
                selectionColor: Theme.selectionTextFill
                selectedTextColor: Theme.selectionText
                selectByMouse: true
                renderType: Text.NativeRendering
                TextEditContext { id: editContext; editor: query }
                focus: true
                Accessible.name: qsTranslate("SearchDialog", "Search Lyrics")
                background: Rectangle {
                    radius: 4
                    color: query.activeFocus || editContext.visible ? Theme.surfaceInput : Theme.controlFillDefault
                    border.color: Theme.controlBorderDefault
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: parent.width - 6
                        anchors.bottom: parent.bottom
                        height: 1
                        color: query.activeFocus || editContext.visible ? Theme.controlBorderFocus : Theme.borderStrong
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
            Caption { Layout.fillWidth: true; text: root.controller.resultCountText }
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
                        backgroundColor: Qt.tint(Theme.surfaceWindow, result.background.color)
                    }
                    background: Rectangle {
                        radius: 6
                        color: result.ListView.isCurrentItem ? Theme.selectionInactiveFill
                             : result.hovered ? Theme.controlFillHover : "transparent"
                    }
                    onClicked: { list.forceActiveFocus(Qt.MouseFocusReason); root.controller.selectRow(index) }
                }
            }
        }
    }
}
