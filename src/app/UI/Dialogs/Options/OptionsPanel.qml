pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls
import "qrc:/ui/Viewport.js" as Viewport

Rectangle {
    id: root
    required property QtObject panel
    required property int sidebarWidth
    readonly property var icons: ["settings_20_regular", "speaker_2_20_regular", "midi_20_regular",
                                 "color_20_regular", "sparkle_20_regular", "flow_20_regular",
                                 "code_20_regular"]
    color: Theme.surfaceWindow
    property bool searching: false

    Connections {
        target: root.panel
        function onSearchRequested() { root.openSearch() }
        function onCancelRequested() { if (!root.dismissTransient()) root.panel.close() }
    }
    function openSearch() {
        searching = true
        search.forceActiveFocus(Qt.ShortcutFocusReason)
        search.selectAll()
    }
    function closeSearch() {
        search.clear()
        searching = false
        navigation.forceActiveFocus(Qt.OtherFocusReason)
    }
    function dismissTransient(): bool {
        if (searching) {
            closeSearch()
            return true
        }
        const page = pages.itemAt(panel.currentPage)
        return page && page.item ? page.item.dismissTransient() : false
    }
    function matches(index) {
        return !searching || panel.pageNames[index].toLocaleLowerCase().includes(search.text.trim().toLocaleLowerCase())
    }
    function navigate(direction, start) {
        for (let i = start; i >= 0 && i < panel.pageNames.length; i += direction) {
            if (matches(i)) {
                panel.currentPage = i
                return true
            }
        }
        return false
    }

    Repeater {
        id: pages
        model: root.icons.length
        delegate: Loader {
            id: nativePage
            required property int index
            objectName: "optionsContent" + index
            readonly property QtObject presenter: root.panel.nativePages[index] || null
            x: root.sidebarWidth
            width: root.width - x
            height: root.height
            active: presenter !== null
            visible: root.panel.currentPage === index
            sourceComponent: index === 0 ? general : index === 1 ? audio : index === 2 ? midi : index === 4 ? inference : index === 5 ? automation : index === 6 ? developer : appearance
            Component {
                id: automation
                AutomationSettings { panel: root.panel; controller: nativePage.presenter }
            }
            Component {
                id: midi
                MidiSettings { panel: root.panel; controller: nativePage.presenter }
            }
            Component {
                id: audio
                AudioSettings { panel: root.panel; controller: nativePage.presenter }
            }
            Component {
                id: inference
                InferenceSettings { panel: root.panel; controller: nativePage.presenter }
            }
            Component {
                id: developer
                DeveloperSettings { panel: root.panel; controller: nativePage.presenter }
            }
            Component {
                id: general
                GeneralSettings { panel: root.panel; controller: nativePage.presenter }
            }
            Component {
                id: appearance
                AppearanceSettings { panel: root.panel; controller: nativePage.presenter }
            }
        }
    }
    function revealControl(item: Item) {
        const page = pages.itemAt(panel.currentPage)
        if (page && page.item)
            page.item.revealControl(item)
    }

    Rectangle {
        width: root.sidebarWidth
        height: parent.height
        color: Theme.surfaceSidebar
        Column {
            x: 8
            y: 8
            width: parent.width - 16
            Basic.TextField {
                id: search
                DialogFocus.tabStop: true
                objectName: "optionsSearch"
                visible: root.searching
                width: parent.width
                height: visible ? 30 : 0
                font: root.panel.controlFont
                placeholderText: qsTranslate("AppOptionsDialog", "Find settings")
                Accessible.name: placeholderText
                color: Theme.textPrimary
                placeholderTextColor: Theme.textSecondary
                selectByMouse: true
                leftPadding: 8
                Controls.TextEditContext { editor: search }
                background: Controls.ControlSurface {
                    fill: Theme.surfaceInput
                    stroke: Theme.accentDefault
                }
                Keys.onEscapePressed: root.closeSearch()
                Keys.onDownPressed: root.navigate(1, root.panel.currentPage + 1)
                Keys.onUpPressed: root.navigate(-1, root.panel.currentPage - 1)
                onAccepted: {
                    if (root.navigate(1, 0))
                        root.closeSearch()
                }
            }
            FocusScope {
                id: navigation
                DialogFocus.tabStop: true
                objectName: "optionsNavigation"
                width: parent.width
                height: Math.min(rows.implicitHeight, Math.max(0, root.height - 16 - search.height))
                focus: true
                activeFocusOnTab: true
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTranslate("AppOptionsDialog", "Options")
                Keys.onDownPressed: root.navigate(1, root.panel.currentPage + 1)
                Keys.onUpPressed: root.navigate(-1, root.panel.currentPage - 1)
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                        if (event.key === Qt.Key_Home)
                            root.navigate(1, 0)
                        else
                            root.navigate(-1, root.panel.pageNames.length - 1)
                        event.accepted = true
                        return
                    }
                    if (event.text.length !== 1 || !event.text.trim())
                        return
                    const at = categorySearch.find(event, root.panel.pageNames.length)
                    if (at >= 0)
                        root.panel.currentPage = at
                }
                Controls.RowSearch {
                    id: categorySearch
                    model: root.panel.pageNames
                    interval: 1000
                }
                Controls.FormScrollView {
                    id: navigationScroll
                    anchors.fill: parent
                    focusPolicy: Qt.NoFocus
                    function revealCurrent() {
                        const tab = categories.itemAt(root.panel.currentPage)
                        if (!tab || !tab.visible) return
                        Viewport.revealControl(contentItem, tab)
                    }
                    onHeightChanged: Qt.callLater(revealCurrent)
                    Connections {
                        target: root.panel
                        function onCurrentPageChanged() { Qt.callLater(navigationScroll.revealCurrent) }
                    }
                    Column {
                        id: rows
                        width: navigationScroll.availableWidth
                        Repeater {
                            id: categories
                            model: root.icons.length
                            delegate: Basic.ItemDelegate {
                                id: tab
                                required property int index
                                objectName: "optionsCategory" + index
                                width: rows.width
                                visible: root.matches(index)
                                readonly property int iconSize: 20
                                readonly property int outerMargin: 2
                                readonly property int contentPadding: 4
                                height: visible ? 2 * (outerMargin + contentPadding)
                                    + root.panel.categoryContentHeight(text, root.panel.controlFont,
                                                                       iconSize) : 0
                                focusPolicy: Qt.NoFocus
                                hoverEnabled: true
                                padding: 0
                                text: root.panel.pageNames[index]
                                readonly property bool selected: root.panel.currentPage === index
                                readonly property color ink: selected ? Theme.textAccent : Theme.textPrimary
                                readonly property color surface: selected ? Theme.selectionFill
                                                               : hovered ? Theme.accentSubtle : "transparent"
                                Accessible.role: Accessible.PageTab
                                Accessible.name: text
                                Accessible.selected: selected
                                onClicked: {
                                    root.panel.currentPage = index
                                    navigation.forceActiveFocus(Qt.MouseFocusReason)
                                }
                                background: Item {
                                    Controls.ControlSurface {
                                        anchors.fill: parent
                                        anchors.topMargin: tab.outerMargin
                                        anchors.bottomMargin: tab.outerMargin
                                        fill: tab.surface
                                        radius: 6
                                    }
                                }
                                contentItem: Item {
                                    Image {
                                        x: tab.contentPadding + 3
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: tab.iconSize
                                        height: tab.iconSize
                                        source: Icons.source(root.icons[tab.index],
                                                tab.ink,
                                                Screen.devicePixelRatio, tab.iconSize)
                                    }
                                    Controls.ThemedLabel {
                                        x: 33
                                        // Item-view text centers integer row and font heights separately.
                                        y: Math.floor(parent.height / 2) - Math.floor(height / 2)
                                        width: parent.width - x - 4
                                        height: implicitHeight
                                        verticalAlignment: Qt.AlignTop
                                        text: tab.text
                                        font: root.panel.controlFont
                                        color: tab.ink
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
