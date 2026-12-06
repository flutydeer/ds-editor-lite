pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import DsEditor.Controls
import "qrc:/ui" as Ui

FocusScope {
    id: config
    required property QtObject editor
    required property font controlFont
    property point rootOrigin
    required property string description
    required property string applyText
    required property string testText
    required property string testTip
    required property Component details
    property int minimumDetailsWidth: 270
    readonly property var colors: editor.colors

    component Info: Ui.ScreenLabel {
        originRoot: config
        rootOrigin: config.rootOrigin
        backgroundColor: config.colors["surface.window"]
        font.family: config.controlFont.family
        font.pointSize: 9
        color: config.colors["status.info"]
        wrap: true
    }
    component Action: Ui.ThemedTextButton {
        originRoot: config
        rootOrigin: config.rootOrigin
        colors: config.colors
        font: config.controlFont
        underlyingColor: config.colors["surface.window"]
    }

    Rectangle { anchors.fill: parent; color: config.colors["surface.window"] }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        Basic.SplitView {
            id: panes
            Layout.fillWidth: true
            Layout.fillHeight: true
            handle: SplitterHighlight {
                implicitWidth: 4
                color: config.colors["border.default"]
                highlighted: Basic.SplitHandle.pressed || Basic.SplitHandle.hovered
            }
            Ui.LyricRuleList {
                Basic.SplitView.minimumWidth: 112
                Basic.SplitView.preferredWidth: Math.ceil((panes.width - 4) * 5 / 16)
                form: config
            }
            Item {
                Basic.SplitView.fillWidth: true
                Basic.SplitView.minimumWidth: config.minimumDetailsWidth
                Info {
                    anchors.fill: parent
                    anchors.margins: 9
                    anchors.leftMargin: 11
                    visible: config.editor.currentRow < 0
                    horizontalAlignment: Qt.AlignHCenter
                    text: qsTranslate("FillLyric::SplitterDetailPanel",
                                      "Select a rule from the list to view or edit details.")
                }
                Loader {
                    anchors.fill: parent
                    anchors.margins: 12
                    active: config.editor.currentRow >= 0
                    sourceComponent: config.details
                }
            }
        }

        RowLayout {
            spacing: 6
            Info {
                Layout.fillWidth: true
                Layout.minimumHeight: 28
                text: config.description
            }
            Action {
                objectName: "applyLyricRules"
                minimumLabelWidth: 60
                text: config.applyText
                onClicked: config.editor.applyConfig()
            }
            Action {
                id: test
                objectName: "jumpToLyricRuleTest"
                minimumLabelWidth: 70
                text: config.testText
                Ui.HoverToolTip { colors: config.colors; text: config.testTip; pressed: test.down }
                onClicked: config.editor.jumpToTestRequested()
            }
        }
    }
}
