pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui

FocusScope {
    id: page
    objectName: "RuleTestTab"
    required property QtObject editor
    required property font controlFont
    property point rootOrigin: Qt.point(0, 0)
    readonly property var colors: editor.colors
    Rectangle { anchors.fill: parent; color: page.colors["surface.window"] }
    component Section: Ui.RuleSection {
        originRoot: page; rootOrigin: page.rootOrigin
        colors: page.colors; controlFont: page.controlFont
        Layout.fillWidth: true
    }
    component Action: Ui.ThemedTextButton {
        font: page.controlFont; colors: page.colors
        originRoot: page; rootOrigin: page.rootOrigin
        underlyingColor: page.colors["surface.window"]
    }
    component Area: Ui.RuleTextArea {
        originRoot: page; rootOrigin: page.rootOrigin
        colors: page.colors; controlFont: page.controlFont
    }
    component Outputs: Section {
        id: result
        required property string description
        required property string buttonText
        required property string buttonName
        required property string tip
        required property string resultText
        required property string outputName
        signal editRules()
        Layout.minimumHeight: 95
        Ui.ScreenLabel {
            anchors.left: parent.left; anchors.right: go.left; anchors.rightMargin: 6
            height: go.height
            font.family: page.controlFont.family; font.pointSize: 9
            text: result.description; color: page.colors["status.info"]; wrap: true
            originRoot: page; rootOrigin: page.rootOrigin; backgroundColor: page.colors["surface.window"]
        }
        Action {
            id: go
            objectName: result.buttonName
            anchors.right: parent.right
            text: result.buttonText
            Basic.ToolTip.text: result.tip; Basic.ToolTip.visible: hovered
            onClicked: result.editRules()
        }
        Area {
            editorName: result.outputName
            anchors.top: go.bottom; anchors.topMargin: 6
            anchors.bottom: parent.bottom; width: parent.width
            readOnly: true; text: result.resultText
            accessibleName: result.title
        }
    }
    ColumnLayout {
        id: resultsLayout
        anchors.fill: parent; anchors.margins: 12
        spacing: 8
        Section {
            id: inputSection
            Layout.preferredHeight: 115
            title: qsTranslate("FillLyric::RuleTestTab", "Input Text")
            Area {
                id: input
                editorName: "testInputEdit"
                width: parent.width; height: 48
                accessibleName: qsTranslate("FillLyric::RuleTestTab", "Input Text")
                placeholderText: qsTranslate("FillLyric::RuleTestTab", "Enter text here, e.g.: \"小酒窝长睫毛是你最美的记号\"")
            }
            Action {
                objectName: "runLyricRuleTest"
                anchors.bottom: parent.bottom; anchors.right: parent.right
                text: qsTranslate("FillLyric::RuleTestTab", "Run Test")
                onClicked: page.editor.runTest(input.text)
            }
        }
        Outputs {
            // The lower result takes the extra pixel when the remaining height is odd.
            Layout.preferredHeight: Math.floor((resultsLayout.height
                                                - inputSection.Layout.preferredHeight
                                                - 2 * resultsLayout.spacing) / 2)
            title: qsTranslate("FillLyric::RuleTestTab", "Step %L1 - Split Result").arg(1)
            description: qsTranslate("FillLyric::RuleTestTab", "Text is split into tokens by splitter rules (applied in order).")
            buttonText: qsTranslate("FillLyric::RuleTestTab", "Edit Splitter >>")
            tip: qsTranslate("FillLyric::RuleTestTab", "Jump to Splitter config tab")
            buttonName: "editSplitterRules"
            outputName: "testSplitOutput"
            resultText: page.editor.splitOutput
            onEditRules: page.editor.jumpToSplitterRequested()
        }
        Outputs {
            Layout.fillHeight: true
            title: qsTranslate("FillLyric::RuleTestTab", "Step %L1 - Tag Result").arg(2)
            description: qsTranslate("FillLyric::RuleTestTab", "Each token from step %L1 is tagged with language/tag by tagger rules (first match wins).").arg(1)
            buttonText: qsTranslate("FillLyric::RuleTestTab", "Edit Tagger >>")
            tip: qsTranslate("FillLyric::RuleTestTab", "Jump to Tagger config tab")
            buttonName: "editTaggerRules"
            outputName: "testTagOutput"
            resultText: page.editor.tagOutput
            onEditRules: page.editor.jumpToTaggerRequested()
        }
    }
}
