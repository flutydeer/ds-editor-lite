pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: form
    required property QtObject dialog
    required property var tabModel
    readonly property font controlFont: ControlStyle.controlFont
    required property Item lyricTab
    Component.onCompleted: {
        lyricTab.parent = lyricPane
        lyricTab.anchors.fill = lyricPane
    }

    FontMetrics { id: tabMetrics; font: form.controlFont }
    SegmentedTabs {
        id: tabs
        objectName: "lyricTabs"
        width: Math.min(implicitWidth, parent.width)
        height: Math.round(tabMetrics.ascent) + Math.round(tabMetrics.descent) + 12
        currentIndex: 0
        x: Math.floor((parent.width - width - 2) / 2)
        tabs: form.tabModel
        controlFont: form.controlFont
        onCurrentIndexChanged: form.dialog.currentTab = currentIndex
        Connections {
            target: form.dialog
            function onCurrentTabChanged() { tabs.currentIndex = form.dialog.currentTab }
        }
    }
    Item {
        anchors.top: tabs.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        Item {
            id: lyricPane
            anchors.fill: parent
            visible: form.dialog.currentTab === 0
        }
        Loader {
            anchors.fill: parent
            active: !!form.dialog.splitterPage
            visible: form.dialog.currentTab === 1
            sourceComponent: SplitterRuleConfig {
                editor: form.dialog.splitterPage
                controlFont: form.controlFont
            }
        }
        Loader {
            anchors.fill: parent
            active: !!form.dialog.taggerPage
            visible: form.dialog.currentTab === 2
            sourceComponent: TaggerRuleConfig {
                editor: form.dialog.taggerPage
                controlFont: form.controlFont
            }
        }
        Loader {
            anchors.fill: parent
            active: !!form.dialog.testPage
            visible: form.dialog.currentTab === 3
            sourceComponent: LyricRuleTest {
                editor: form.dialog.testPage
                controlFont: form.controlFont
            }
        }
    }
}
