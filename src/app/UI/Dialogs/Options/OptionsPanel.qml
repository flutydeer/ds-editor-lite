pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls
import "qrc:/ui/Viewport.js" as Viewport

Item {
    id: root
    required property QtObject panel
    required property int sidebarWidth
    readonly property OptionsCatalog catalog: OptionsCatalog {}
    readonly property string query: search.text.trim()
    readonly property bool hasQuery: query.length > 0
    readonly property var results: catalog.search(query, {
        hasAutomationError: panel.automationError.length > 0,
        hasGpu: panel.gpuRowVisible
    })
    readonly property var groups: hasQuery ? buildGroups() : []
    readonly property string accentHex: {
        const accent = Theme.textAccent
        function channel(value) {
            const text = Math.round(value * 255).toString(16)
            return text.length === 1 ? "0" + text : text
        }
        return "#" + channel(accent.r) + channel(accent.g) + channel(accent.b)
    }
    onQueryChanged: resultsScroller.contentY = 0
    Connections {
        target: root.panel
        function onSearchRequested() { root.openSearch() }
        function onCancelRequested() { if (!root.dismissTransient()) root.panel.close() }
    }
    function openSearch() {
        search.forceActiveFocus(Qt.ShortcutFocusReason)
        search.selectAll()
    }
    function clearQuery() {
        search.text = ""
    }
    function dismissTransient(): bool {
        if (hasQuery) {
            clearQuery()
            search.forceActiveFocus(Qt.OtherFocusReason)
            return true
        }
        if (search.activeFocus) {
            navigation.forceActiveFocus(Qt.OtherFocusReason)
            return true
        }
        const page = pages.itemAt(panel.currentPage)
        return page && page.item ? page.item.dismissTransient() : false
    }
    function navigate(direction, start) {
        for (let index = start; index >= 0 && index < panel.pageNames.length; index += direction) {
            selectPage(index)
            return true
        }
        return false
    }
    function selectPage(index) {
        if (index < 0 || index >= panel.pageNames.length)
            return
        if (hasQuery)
            clearQuery()
        panel.currentPage = index
    }
    function openResult(result) {
        if (!result)
            return
        clearQuery()
        panel.currentPage = result.pageIndex
        Qt.callLater(function() {
            search.forceActiveFocus(Qt.OtherFocusReason)
            root.revealSetting(result.name)
        })
    }
    function revealSetting(name) {
        const page = pages.itemAt(panel.currentPage)
        if (page && page.item) {
            if (!page.item.revealRow(name))
                console.warn("Options: cannot reveal settings row", name)
        }
    }
    function buildGroups() {
        const groups = []
        const byPage = {}
        for (let index = 0; index < results.length; ++index) {
            const hit = results[index]
            let group = byPage[hit.pageIndex]
            if (!group) {
                const title = root.panel.pageNames[hit.pageIndex] || ""
                group = {
                    pageIndex: hit.pageIndex,
                    title: title,
                    icon: root.panel.pageIcon(hit.pageIndex),
                    entries: []
                }
                byPage[hit.pageIndex] = group
                groups.push(group)
            }
            const pageName = root.panel.pageNames[hit.pageIndex] || ""
            const entry = {
                pageIndex: hit.pageIndex,
                name: hit.name,
                label: hit.label,
                help: hit.help,
                path: pageName + (hit.sectionTitle ? " › " + hit.sectionTitle : "")
            }
            group.entries.push(entry)
        }
        return groups
    }
    function escapeHtml(value) {
        return String(value).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
            .replace(/"/g, "&quot;").replace(/'/g, "&#39;")
    }
    function highlight(value) {
        const text = String(value || "")
        const tokens = query.toLocaleLowerCase().split(/\s+/).filter(Boolean)
        const unique = []
        for (let index = 0; index < tokens.length; ++index) {
            if (!unique.includes(tokens[index]))
                unique.push(tokens[index])
        }
        if (!unique.length)
            return escapeHtml(text)
        unique.sort((a, b) => b.length - a.length)
        const pattern = unique.map(token => token.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")).join("|")
        const matcher = new RegExp("(" + pattern + ")", "gi")
        return text.split(matcher).map((part, index) => index % 2 === 1
            ? "<font color=\"" + accentHex + "\">" + escapeHtml(part) + "</font>"
            : escapeHtml(part)).join("")
    }

    Repeater {
        id: pages
        model: root.panel.pageNames.length
        delegate: Loader {
            required property int index
            objectName: "optionsContent" + index
            readonly property QtObject presenter: root.panel.nativePages[index] || null
            x: root.sidebarWidth
            width: root.width - x
            height: root.height
            visible: root.panel.currentPage === index && !root.hasQuery
            onPresenterChanged: {
                if (presenter)
                    setSource(root.panel.pageSource(index), {panel: root.panel, controller: presenter})
            }
        }
    }
    function revealControl(item: Item) {
        const page = pages.itemAt(panel.currentPage)
        if (page && page.item)
            page.item.revealControl(item)
    }

    Item {
        id: searchView
        objectName: "optionsSearchView"
        x: root.sidebarWidth
        width: root.width - x
        height: root.height
        visible: root.hasQuery
        Flickable {
            id: resultsScroller
            anchors.fill: parent
            anchors.bottomMargin: 8
            clip: true
            contentWidth: width
            contentHeight: resultsColumn.implicitHeight + 2 * UiMetrics.pagePadding
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            Column {
                id: resultsColumn
                x: UiMetrics.pagePadding
                y: UiMetrics.pagePadding
                width: Math.max(0, resultsScroller.width - 2 * UiMetrics.pagePadding)
                spacing: 24
                Repeater {
                    model: root.groups
                    delegate: Column {
                        id: groupColumn
                        required property var modelData
                        width: resultsColumn.width
                        spacing: 4
                        Row {
                            x: 4
                            spacing: 8
                            Controls.EditorIcon {
                                width: 20
                                height: 20
                                side: 20
                                glyph: groupColumn.modelData.icon
                                tint: Theme.textPrimary
                            }
                            Controls.ThemedLabel {
                                objectName: "optionsSearchGroupTitle"
                                            + groupColumn.modelData.pageIndex
                                height: 24
                                text: groupColumn.modelData.title
                                font: Qt.font({family: root.panel.controlFont.family,
                                               pixelSize: UiMetrics.emphasisPixels,
                                               weight: Font.DemiBold})
                                color: Theme.textPrimary
                            }
                        }
                        Column {
                            id: groupEntries
                            x: 24
                            width: parent.width - x
                            spacing: 4
                            Repeater {
                                model: groupColumn.modelData.entries
                                delegate: Item {
                                    id: resultEntry
                                    required property var modelData
                                    required property int index
                                    objectName: "optionsSearchResult_" + modelData.name
                                    width: groupEntries.width
                                    height: resultContent.implicitHeight + 16
                                    Accessible.role: Accessible.ListItem
                                    Accessible.name: modelData.label + ", " + modelData.path
                                    Rectangle {
                                        objectName: "optionsSearchResultBackground"
                                        anchors.fill: parent
                                        radius: UiMetrics.panelRadius
                                        color: resultHover.hovered ? Theme.accentSubtle : "transparent"
                                    }
                                    HoverHandler { id: resultHover }
                                    TapHandler {
                                        onTapped: root.openResult(resultEntry.modelData)
                                    }
                                    Column {
                                        id: resultContent
                                        x: 8
                                        y: 8
                                        width: parent.width - 16
                                        spacing: 4
                                        Text {
                                            objectName: "optionsSearchResultTitle"
                                            width: parent.width
                                            textFormat: Text.StyledText
                                            text: root.highlight(resultEntry.modelData.label)
                                            color: Theme.textPrimary
                                            font: UiMetrics.labelFont(root.panel.controlFont, UiMetrics.emphasisPixels)
                                            wrapMode: Text.Wrap
                                        }
                                        Controls.ThemedLabel {
                                            objectName: "optionsSearchResultPath"
                                            width: parent.width
                                            text: resultEntry.modelData.path
                                            font: UiMetrics.labelFont(root.panel.controlFont, UiMetrics.captionPixels)
                                            color: Theme.textSecondary
                                        }
                                        Text {
                                            objectName: "optionsSearchResultHelp"
                                            visible: text.length > 0
                                            width: parent.width
                                            textFormat: Text.StyledText
                                            text: root.highlight(resultEntry.modelData.help)
                                            color: Theme.textSecondary
                                            font: UiMetrics.labelFont(root.panel.controlFont, UiMetrics.captionPixels)
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Controls.ScrollableViewport { viewport: resultsScroller }
        Column {
            objectName: "optionsSearchEmpty"
            visible: root.results.length === 0
            anchors.top: parent.top
            anchors.topMargin: 24
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width - 2 * UiMetrics.pagePadding, 520)
            spacing: 4
            Controls.ThemedLabel {
                objectName: "optionsSearchEmptyTitle"
                width: parent.width
                horizontalAlignment: Qt.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTranslate("OptionsCatalog", "No settings match “%1”.").arg(root.query)
                font: root.labelFont(UiMetrics.labelPixels)
                color: Theme.textSecondary
            }
            Controls.ThemedLabel {
                objectName: "optionsSearchEmptyHint"
                width: parent.width
                horizontalAlignment: Qt.AlignHCenter
                text: qsTranslate("OptionsCatalog", "Try a shorter keyword.")
                font: root.labelFont(UiMetrics.labelPixels)
                color: Theme.textSecondary
            }
        }
    }

    function labelFont(pixels) {
        return UiMetrics.labelFont(root.panel.controlFont, pixels)
    }

    Rectangle {
        width: root.sidebarWidth
        height: parent.height
        color: Theme.surfaceSidebar
        Column {
            x: 8
            y: 8
            width: parent.width - 16
            spacing: 8
            Item {
                id: searchField
                width: parent.width
                height: search.implicitHeight
                Controls.ThemedTextField {
                    id: search
                    DialogFocus.tabStop: true
                    objectName: "optionsSearch"
                    anchors.fill: parent
                    font: root.panel.controlFont
                    placeholderText: qsTranslate("AppOptionsDialog", "Find settings")
                    Accessible.name: qsTranslate("AppOptionsDialog", "Find settings")
                    leftPadding: 28
                    rightPadding: search.text.length > 0 ? 28 : 9
                    Keys.onDownPressed: {
                        if (!root.hasQuery)
                            root.navigate(1, root.panel.currentPage + 1)
                    }
                    Keys.onUpPressed: {
                        if (!root.hasQuery)
                            root.navigate(-1, root.panel.currentPage - 1)
                    }
                }
                Controls.EditorIcon {
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    side: 14
                    glyph: "search_16_regular"
                    tint: Theme.textSecondary
                }
                Controls.ThemedTextButton {
                    id: clearSearch
                    objectName: "optionsSearchClear"
                    visible: search.text.length > 0
                    anchors.right: parent.right
                    anchors.rightMargin: 3
                    anchors.verticalCenter: parent.verticalCenter
                    width: 22
                    height: 22
                    focusPolicy: Qt.NoFocus
                    outlined: false
                    flat: true
                    Accessible.name: qsTranslate("AppOptionsDialog", "Clear search")
                    contentItem: Controls.EditorIcon {
                        side: 12
                        glyph: "dismiss_12_regular"
                        tint: Theme.textSecondary
                    }
                    onClicked: {
                        search.clear()
                        search.forceActiveFocus(Qt.OtherFocusReason)
                    }
                }
            }
            FocusScope {
                id: navigation
                DialogFocus.tabStop: true
                objectName: "optionsNavigation"
                width: parent.width
                height: Math.min(rows.implicitHeight, Math.max(0, root.height - 16
                                                               - parent.spacing - searchField.height))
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
                        root.selectPage(at)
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
                    onAvailableHeightChanged: revealCurrent()
                    Connections {
                        target: root.panel
                        function onCurrentPageChanged() { navigationScroll.revealCurrent() }
                    }
                    Column {
                        id: rows
                        width: navigationScroll.availableWidth
                        onPositioningComplete: navigationScroll.revealCurrent()
                        Repeater {
                            id: categories
                            model: root.panel.pageNames.length
                            delegate: Basic.ItemDelegate {
                                id: tab
                                required property int index
                                objectName: "optionsCategory" + index
                                width: rows.width
                                readonly property int iconSize: 20
                                readonly property int outerMargin: 2
                                readonly property int contentPadding: 4
                                height: 2 * outerMargin
                                    + ControlStyle.listItemHeight(root.panel.controlFont, iconSize)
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
                                    root.selectPage(index)
                                    navigation.forceActiveFocus(Qt.MouseFocusReason)
                                }
                                background: Item {
                                    Controls.ControlSurface {
                                        anchors.fill: parent
                                        anchors.topMargin: tab.outerMargin
                                        anchors.bottomMargin: tab.outerMargin
                                        fill: tab.surface
                                        radius: UiMetrics.itemRadius
                                    }
                                }
                                contentItem: Item {
                                    Controls.EditorIcon {
                                        x: tab.contentPadding + 3
                                        anchors.verticalCenter: parent.verticalCenter
                                        side: tab.iconSize
                                        glyph: root.panel.pageIcon(tab.index)
                                        tint: tab.ink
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
