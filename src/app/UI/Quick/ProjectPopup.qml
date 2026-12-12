pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

FocusScope {
    id: popup
    objectName: "projectPopup"
    required property QtObject controller
    readonly property font controlFont: controller.controlFont
    readonly property real recentRowHeight: 46
    readonly property int frameInset: controller.nativePopupFrame ? 0 : 1
    readonly property int actionMargin: 12
    readonly property int listMargin: 6
    // A painted frame moves the content origin without changing the preferred window size.
    readonly property real headerHeight: 2 * actionMargin + actions.height + recentTitle.height + listMargin
    implicitWidth: 360
    implicitHeight: headerHeight + Math.max(1, recentRows.count) * recentRowHeight + listMargin

    Connections {
        target: popup.controller
        function onFocusRequested(keyboard) {
            if (keyboard) newProject.forceActiveFocus(Qt.TabFocusReason)
            else popup.forceActiveFocus(Qt.PopupFocusReason)
        }
        function onClosingPopup() { moreMenu.close() }
        function onEscapePressed() {
            if (moreMenu.visible) moreMenu.close()
            else popup.controller.dismiss()
        }
    }

    function showMore(anchor: Item, path: string, current: bool, keyboard: bool) {
        if (!anchor)
            return
        moreMenu.targetPath = path
        moreMenu.targetIsCurrent = current
        moreMenu.opener = anchor
        moreMenu.selectFirst = keyboard
        anchor.forceActiveFocus(Qt.PopupFocusReason)
        moreMenu.popup(anchor, PopupWindowStyle.below(anchor, Qt.size(moreMenu.width, moreMenu.height)))
    }

    function focusControl(item: Item, reason: int) {
        if (item) {
            item.forceActiveFocus(reason)
            const location = recentList.contentItem.mapFromItem(item, 0, 0)
            if (location.y >= 0) {
                const maxY = Math.max(0, recentList.contentHeight - recentList.height)
                const bottom = location.y + item.height
                recentList.contentY = Math.max(0, Math.min(maxY, location.y < recentList.contentY
                    ? location.y : Math.max(recentList.contentY, bottom - recentList.height)))
            }
        }
    }

    Keys.onPressed: (event) => {
        const keys = [Qt.Key_Tab, Qt.Key_Backtab, Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right]
        if (!keys.includes(event.key))
            return

        const controls = [newProject, openProject]
        for (let i = 0; i < recentRows.count; ++i) {
            const row = recentRows.itemAt(i)
            controls.push(row.projectButton, row.moreButton)
        }
        const current = controls.findIndex(item => item.activeFocus)
        let next = Math.max(0, current)
        if (event.key === Qt.Key_Tab)
            next = current + 1
        else if (event.key === Qt.Key_Backtab)
            next = current < 0 ? controls.length - 1 : current - 1
        else if (event.key === Qt.Key_Up)
            next = Math.max(0, current - 2)
        else if (event.key === Qt.Key_Down)
            next = current < 2 ? Math.min(2, controls.length - 1)
                               : Math.min(controls.length - 1, current + 2)
        else if (event.key === Qt.Key_Right && current >= 0 && current % 2 === 0)
            next = current + 1
        else if (event.key === Qt.Key_Left && current > 0 && current % 2 !== 0)
            next = current - 1
        popup.focusControl(controls[(next + controls.length) % controls.length], Qt.TabFocusReason)
        event.accepted = true
    }

    FontMetrics { id: metrics; font: popup.controlFont }

    Rectangle {
        anchors.fill: parent
        color: Theme.surfacePopup
        border.color: Theme.controlBorderDefault
        border.width: popup.frameInset
    }

    Row {
        id: actions
        x: popup.frameInset + popup.actionMargin
        y: popup.frameInset + popup.actionMargin
        width: popup.width - 2 * x
        height: 28
        spacing: 6

        ActionButton {
            id: newProject
            objectName: "newProject"
            text: qsTr("New")
            glyph: "document_add_16_regular"
            onClicked: popup.controller.requestNewProject()
        }

        ActionButton {
            id: openProject
            objectName: "openProject"
            text: qsTr("Open...")
            glyph: "folder_open_16_regular"
            onClicked: popup.controller.requestOpenProject()
        }
    }

    Text {
        id: recentTitle
        x: actions.x
        y: actions.y + actions.height + popup.actionMargin
        width: actions.width
        height: Math.ceil(metrics.height)
        text: qsTr("Recent Projects")
        font: popup.controlFont
        renderType: Text.NativeRendering
        color: Theme.textSecondary
        verticalAlignment: Text.AlignVCenter
    }

    Flickable {
        id: recentList
        x: popup.frameInset + popup.listMargin
        y: popup.frameInset + popup.headerHeight
        width: popup.width - 2 * x
        height: Math.max(0, popup.height - popup.headerHeight - popup.listMargin)
        contentWidth: width
        contentHeight: list.height
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick

        Column {
            id: list
            objectName: "filePopupRecentList"
            width: recentList.width

            Text {
                objectName: "filePopupEmptyLabel"
                width: list.width
                height: popup.recentRowHeight
                visible: recentRows.count === 0
                text: qsTr("(No Recent Projects)")
                font: popup.controlFont
                renderType: Text.NativeRendering
                color: Theme.textSecondary
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }

            Repeater {
                id: recentRows
                model: popup.controller.recentProjects

                delegate: Item {
                    id: row
                    objectName: "filePopupRecentItem"
                    required property var modelData
                    readonly property string fullPath: modelData.path
                    readonly property bool current: modelData.current
                    property alias projectButton: project
                    property alias moreButton: more
                    width: list.width
                    height: popup.recentRowHeight

                    Rectangle {
                        anchors.fill: parent
                        radius: 4
                        color: project.hovered || more.hovered
                               ? (row.current ? Theme.controlFillHover : Theme.controlFillDefault)
                               : "transparent"
                    }

                    Basic.Button {
                        id: project
                        objectName: "openRecentProject"
                        width: row.width - more.width - 6
                        height: row.height
                        padding: 0
                        horizontalPadding: 0
                        hoverEnabled: true
                        focusPolicy: Qt.TabFocus
                        Accessible.name: row.modelData.name
                        Accessible.description: row.fullPath
                        onClicked: popup.controller.requestRecentProject(row.fullPath)
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        background: Rectangle {
                            radius: 4
                            color: "transparent"
                            border.width: project.visualFocus ? 1 : 0
                            border.color: Theme.controlBorderFocus
                        }

                        contentItem: Item {
                            Column {
                                x: 8
                                width: Math.max(0, parent.width - x - 6)
                                anchors.verticalCenter: parent.verticalCenter

                                Text {
                                    objectName: "filePopupRecentName"
                                    width: parent.width
                                    text: row.modelData.name
                                    font: row.current ? popup.controller.currentProjectFont
                                                      : popup.controlFont
                                    renderType: Text.NativeRendering
                                    color: row.current ? Theme.textAccent : Theme.textPrimary
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                }
                                Text {
                                    objectName: "filePopupRecentPath"
                                    width: parent.width
                                    text: row.fullPath
                                    font: popup.controlFont
                                    renderType: Text.NativeRendering
                                    color: row.current ? Theme.textAccent : Theme.textSecondary
                                    textFormat: Text.PlainText
                                    clip: true
                                }
                            }
                        }
                        HoverHandler { id: pathHover }
                        ScreenToolTip {
                            parent: project
                            pointerPosition: pathHover.point.position
                            text: row.fullPath
                            visible: pathHover.hovered && !moreMenu.visible
                        }
                    }

                    Basic.Button {
                        id: more
                        objectName: "filePopupMoreButton"
                        x: row.width - width - 6
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        padding: 0
                        hoverEnabled: true
                        focusPolicy: Qt.TabFocus
                        Accessible.role: Accessible.ButtonMenu
                        Accessible.name: moreMenu.title
                        Accessible.description: row.modelData.name
                        onClicked: popup.showMore(more, row.fullPath, row.current, visualFocus)
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        background: Rectangle {
                            radius: 4
                            color: more.down ? Theme.controlFillPressed
                                 : more.hovered ? Theme.controlFillHover : "transparent"
                            border.width: more.visualFocus ? 1 : 0
                            border.color: Theme.controlBorderFocus
                        }
                        contentItem: Item {
                            PixelAlignedImage {
                                anchors.centerIn: parent
                                width: 16
                                height: 16
                                source: Icons.source("more_vertical_16_regular",
                                                     Theme.iconSecondary, Screen.devicePixelRatio)
                            }
                        }
                    }
                }
            }
        }
    }

    Basic.Menu {
        id: moreMenu
        objectName: "filePopupMoreMenu"
        title: qsTr("Recent Projects")
        property string targetPath
        property bool targetIsCurrent: false
        property Item opener
        property bool selectFirst: false
        popupType: Basic.Popup.Window
        closePolicy: Basic.Popup.CloseOnEscape | Basic.Popup.CloseOnPressOutside
        focus: true
        padding: 6
        width: Math.max(reveal.implicitWidth, remove.implicitWidth) + leftPadding + rightPadding
        contentItem: ListView {
            id: entries
            implicitHeight: contentHeight
            model: moreMenu.contentModel
            currentIndex: moreMenu.currentIndex
            interactive: false
            keyNavigationEnabled: false
        }
        background: PopupSurface {
            popup: moreMenu
            color: Theme.surfacePopup
            outline: Theme.controlBorderDefault
        }
        onOpened: {
            if (selectFirst)
                currentIndex = 0
        }
        onClosed: {
            if (popup.visible && opener && opener.visible)
                opener.forceActiveFocus(Qt.PopupFocusReason)
            opener = null
        }
        QuickMenuChoice {
            id: reveal
            objectName: "revealRecentProject"
            menuFont: popup.controlFont
            text: qsTr("Show in Folder")
            glyph: "folder_open_16_regular"
            onTriggered: popup.controller.revealRecentProject(moreMenu.targetPath)
        }
        Basic.MenuSeparator {
            topPadding: 3
            bottomPadding: 3
            contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle }
        }
        QuickMenuChoice {
            id: remove
            objectName: "removeRecentProject"
            menuFont: popup.controlFont
            text: qsTr("Remove")
            glyph: "subtract_16_regular"
            enabled: !moreMenu.targetIsCurrent
            onTriggered: popup.controller.removeRecentProject(moreMenu.targetPath)
        }
    }

    component ActionButton: Basic.Button {
        id: action
        required property string glyph
        width: (actions.width - actions.spacing) / 2
        height: actions.height
        padding: 0
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        font: popup.controlFont
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        background: Rectangle {
            radius: 4
            readonly property color fill: action.down ? Theme.controlFillPressed
                                           : action.hovered ? Theme.controlFillHover : Theme.controlFillDefault
            // The button's panel and bevel used the same fill on the popup surface.
            color: Qt.rgba(fill.r, fill.g, fill.b, 1 - Math.pow(1 - fill.a, 2))
            border.width: action.visualFocus ? 1 : 0
            border.color: Theme.controlBorderFocus
        }
        contentItem: Item {
            Row {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: -2
                spacing: 2
                PixelAlignedImage {
                    readonly property color ink: Theme.iconPrimary
                    width: 16
                    height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    source: Icons.source(action.glyph, ink, Screen.devicePixelRatio)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, action.width - 38)
                    text: action.text
                    font: action.font
                    elide: Text.ElideRight
                    renderType: Text.NativeRendering
                    color: action.down ? Theme.controlForegroundPressed : Theme.controlForegroundDefault
                }
            }
        }
    }
}
