pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui

Ui.LyricRuleConfig {
    id: page
    objectName: "TaggerConfigTab"
    description: qsTranslate("FillLyric::TaggerConfigTab",
                             'Tagger rules affect all split modes. Rules only match tokens with language="unknown"; first match wins.')
    applyText: qsTranslate("FillLyric::TaggerConfigTab", "Apply")
    testText: qsTranslate("FillLyric::TaggerConfigTab", "Test >>")
    testTip: qsTranslate("FillLyric::TaggerConfigTab", "Jump to Test tab to preview split/tag results")
    minimumDetailsWidth: 434

    component Caption: Ui.ScreenLabel {
        Layout.preferredWidth: implicitWidth
        Layout.preferredHeight: implicitHeight
        originRoot: page
        rootOrigin: page.rootOrigin
        backgroundColor: page.colors["surface.window"]
        font: page.controlFont
        color: page.colors["text.primary"]
    }
    component Info: Caption {
        Layout.fillWidth: true
        font.pointSize: 9
        color: page.colors["status.info"]
        wrap: true
    }
    component Action: Ui.ThemedTextButton {
        originRoot: page
        rootOrigin: page.rootOrigin
        underlyingColor: page.colors["surface.window"]
        colors: page.colors
        font: page.controlFont
    }
    component Field: Ui.ThemedTextField {
        originRoot: page
        rootOrigin: page.rootOrigin
        underlyingColor: page.colors["surface.window"]
        colors: page.colors
        font: page.controlFont
    }
    component Choice: Ui.ThemedChoice {
        originRoot: page
        rootOrigin: page.rootOrigin
        underlyingColor: page.colors["surface.window"]
        colors: page.colors
        font: page.controlFont
    }
    component Area: Ui.RuleTextArea {
        originRoot: page
        rootOrigin: page.rootOrigin
        colors: page.colors
        controlFont: page.controlFont
    }

    details: StackLayout {
        currentIndex: page.editor.canRemove ? 1 : 0

        ColumnLayout {
            spacing: 6
            Caption {
                Layout.fillWidth: true
                text: qsTranslate("FillLyric::TaggerDetailPanel", "%1  (built-in)")
                          .arg(page.editor.ruleLanguage)
            }
            Caption {
                id: builtInCaption
                Layout.fillWidth: true
                text: qsTranslate("FillLyric::TaggerDetailPanel", "Entries:")
            }
            Area {
                Layout.fillWidth: true
                Layout.fillHeight: true
                editorName: "taggerBuiltinEntries"
                accessibleName: builtInCaption.text
                readOnly: true
                text: page.editor.builtinEntries
            }
            Info {
                text: qsTranslate("FillLyric::TaggerDetailPanel", "Built-in rules cannot be edited.")
            }
        }

        ColumnLayout {
            spacing: 6
            RowLayout {
                spacing: 6
                Caption {
                    id: languageCaption
                    text: qsTranslate("FillLyric::TaggerDetailPanel", "Language:")
                }
                Choice {
                    id: languages
                    objectName: "taggerRuleLanguageChoice"
                    Layout.fillWidth: true
                    Accessible.name: languageCaption.text
                    editable: true
                    model: page.editor.knownLanguages
                    currentIndex: model.indexOf(page.editor.ruleLanguage)
                    editText: page.editor.ruleLanguage
                    onActivated: index => page.editor.setRuleLanguage(textAt(index))
                    contentItem: Field {
                        objectName: "taggerRuleLanguage"
                        Accessible.name: languageCaption.text
                        leftPadding: 0
                        rightPadding: 0
                        background: null
                        text: languages.editText
                        onTextEdited: page.editor.setRuleLanguage(text)
                    }
                }
            }

            RowLayout {
                Caption {
                    Layout.fillWidth: true
                    text: qsTranslate("FillLyric::TaggerDetailPanel", "Entries:")
                }
                Action {
                    objectName: "addTaggerEntry"
                    text: qsTranslate("FillLyric::TaggerDetailPanel", "+ Add Entry")
                    onClicked: {
                        entryScroll.entryToReveal = entryRepeater.count
                        page.editor.addEntry()
                    }
                }
            }
            Basic.ScrollView {
                id: entryScroll
                objectName: "taggerEntries"
                Layout.fillWidth: true
                Layout.fillHeight: true
                property int entryToReveal: -1
                contentWidth: availableWidth
                contentHeight: entryRows.implicitHeight
                clip: true
                Basic.ScrollBar.horizontal.policy: Basic.ScrollBar.AlwaysOff
                Basic.ScrollBar.vertical.visible: contentHeight > availableHeight

                function revealBottom() {
                    const view = contentItem
                    const entry = entryRepeater.itemAt(entryToReveal)
                    if (!view || !entry || !entry.height || (entryToReveal > 0 && entry.y <= 0) ||
                            entry.y + entry.height > view.contentHeight)
                        return
                    entryToReveal = -1
                    view.cancelFlick()
                    view.contentY = view.originY + Math.max(0, view.contentHeight - view.height)
                }

                function scheduleReveal() {
                    if (entryToReveal >= 0)
                        Qt.callLater(revealBottom)
                }

                // The new row can be created before the scroll view receives its final geometry.
                Connections {
                    target: entryScroll.contentItem
                    function onContentHeightChanged() { entryScroll.scheduleReveal() }
                }
                Connections {
                    target: page.editor
                    function onCurrentRuleChanged() { entryScroll.entryToReveal = -1 }
                }

                ColumnLayout {
                    id: entryRows
                    width: entryScroll.availableWidth
                    height: implicitHeight
                    spacing: 6
                    Repeater {
                        id: entryRepeater
                        model: page.editor.entries
                        delegate: ColumnLayout {
                            id: entry
                            required property int index
                            required property string entryType
                            required property string entryTag
                            required property string entryValues
                            required property bool entryDiscard
                            objectName: "taggerEntry" + index
                            Layout.fillWidth: true
                            spacing: 6
                            onYChanged: if (index === entryScroll.entryToReveal) entryScroll.scheduleReveal()
                            onHeightChanged: if (index === entryScroll.entryToReveal) entryScroll.scheduleReveal()
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: 4
                                Layout.rightMargin: 4
                                spacing: 6
                                Caption {
                                    id: typeCaption
                                    text: qsTranslate("FillLyric::TaggerDetailPanel", "Type:")
                                }
                                Choice {
                                    objectName: "taggerEntryType" + entry.index
                                    Layout.minimumWidth: 84
                                    Accessible.name: typeCaption.text
                                    model: entry.entryType === "dict" ? ["regex", "array", "dict"]
                                                                      : ["regex", "array"]
                                    currentIndex: model.indexOf(entry.entryType)
                                    onActivated: index => page.editor.setEntryType(entry.index, textAt(index))
                                }
                                Caption {
                                    id: tagCaption
                                    text: qsTranslate("FillLyric::TaggerDetailPanel", "Tag:")
                                }
                                Field {
                                    objectName: "taggerEntryTag" + entry.index
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 40
                                    Accessible.name: tagCaption.text
                                    text: entry.entryTag
                                    onTextEdited: page.editor.setEntryTag(entry.index, text)
                                }
                                Ui.DialogCheckBox {
                                    objectName: "taggerEntryDiscard" + entry.index
                                    text: qsTranslate("FillLyric::TaggerDetailPanel", "Discard")
                                    font: page.controlFont
                                    colors: page.colors
                                    originRoot: page
                                    rootOrigin: page.rootOrigin
                                    checked: entry.entryDiscard
                                    onToggled: page.editor.setEntryDiscard(entry.index, checked)
                                }
                                Action {
                                    objectName: "removeTaggerEntry" + entry.index
                                    text: qsTranslate("FillLyric::TaggerDetailPanel", "Remove")
                                    onClicked: page.editor.removeEntry(entry.index)
                                }
                            }
                            Area {
                                Layout.fillWidth: true
                                Layout.leftMargin: 4
                                Layout.rightMargin: 4
                                Layout.preferredHeight: 60
                                editorName: "taggerEntryValues" + entry.index
                                accessibleName: qsTranslate("FillLyric::TaggerDetailPanel", "Values")
                                text: entry.entryValues
                                onEdited: value => page.editor.setEntryValues(entry.index, value)
                            }
                        }
                    }
                }
            }
            Info {
                text: qsTranslate("FillLyric::TaggerDetailPanel",
                                  "Language must be a G2p-registered code (e.g. cmn, eng, jpn, yue).\nRegex values are merged with | for FullMatch. Array values are exact match.")
            }
        }
    }
}
