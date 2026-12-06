pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/ScreenGeometry.js" as Geometry

Item {
    id: form
    required property QtObject dialog
    required property var tabModel
    required property font controlFont
    property point rootOrigin
    readonly property alias lyricPane: lyricPane
    readonly property point pageOrigin: Geometry.screenOrigin(pages, form, rootOrigin)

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
        restFill: form.dialog.dialogColors["accent.subtle"]
        hoverFill: form.dialog.dialogColors["control.fill.hover"]
        checkedFill: form.dialog.dialogColors["selection.fill"]
        ink: form.dialog.dialogColors["text.primary"]
        checkedInk: form.dialog.dialogColors["text.accent"]
        underlyingColor: form.dialog.dialogColors["surface.panel"]
        windowOrigin: Geometry.screenOrigin(tabs, form, form.rootOrigin)
        onCurrentIndexChanged: form.dialog.currentTab = currentIndex
        Connections {
            target: form.dialog
            function onCurrentTabChanged() { tabs.currentIndex = form.dialog.currentTab }
        }
    }
    Item {
        id: pages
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
                rootOrigin: form.pageOrigin
            }
        }
        Loader {
            anchors.fill: parent
            active: !!form.dialog.taggerPage
            visible: form.dialog.currentTab === 2
            sourceComponent: TaggerRuleConfig {
                editor: form.dialog.taggerPage
                controlFont: form.controlFont
                rootOrigin: form.pageOrigin
            }
        }
        Loader {
            anchors.fill: parent
            active: !!form.dialog.testPage
            visible: form.dialog.currentTab === 3
            sourceComponent: LyricRuleTest {
                editor: form.dialog.testPage
                controlFont: form.controlFont
                rootOrigin: form.pageOrigin
            }
        }
    }
}
