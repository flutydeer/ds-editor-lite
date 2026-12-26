pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

FocusScope {
    id: form
    focus: true
    required property string html
    required property var links
    required property url iconSource
    required property size iconSize
    required property int naturalWidth
    required property int naturalHeight
    required property font controlFont
    required property string okText
    implicitWidth: naturalWidth + 24
    implicitHeight: scroll.y + Math.max(naturalHeight, Math.ceil(description.contentHeight))
                    + 12 + commands.height

    Connections {
        target: form.Window.window
        function onVisibleChanged() {
            if (!form.Window.window?.visible) return
            commands.prepareForShow()
            description.forceActiveFocus(Qt.OtherFocusReason)
        }
    }

    Image {
        id: icon
        visible: form.iconSize.width > 0
        anchors.top: parent.top
        anchors.topMargin: UiMetrics.sectionSpacing
        anchors.horizontalCenter: parent.horizontalCenter
        width: form.iconSize.width
        height: visible ? form.iconSize.height : 0
        source: form.iconSource
    }

    Basic.ScrollView {
        id: scroll
        readonly property ScrollGesture scrolling: ScrollGesture { viewport: scroll.contentItem }
        anchors.top: icon.bottom
        anchors.topMargin: icon.visible ? 12 : 0
        anchors.bottom: commands.top
        anchors.bottomMargin: UiMetrics.sectionSpacing
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        contentWidth: availableWidth
        clip: true
        Basic.ScrollBar.horizontal.policy: Basic.ScrollBar.AlwaysOff

        ThemedTextArea {
            id: description
            scrollView: scroll
            focus: true
            objectName: "aboutDescription"
            width: scroll.availableWidth
            padding: 0
            leftPadding: 0
            text: form.html
            font: form.controlFont
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.WordWrap
            readOnly: true
            Connections {
                target: description.editContext
                function onFocusLost() { description.clearKeyboardLink() }
            }
            activeFocusOnTab: true
            onLinkActivated: link => Qt.openUrlExternally(link)

            property int keyboardLink: -1
            function currentLink() {
                const link = form.links[keyboardLink]
                return link && selectionStart === link.start && selectionEnd === link.end ? link : null
            }
            function clearKeyboardLink() {
                if (currentLink())
                    deselect()
                keyboardLink = -1
            }
            onActiveFocusChanged: {
                if (!activeFocus && !editContext.ownsFocus())
                    clearKeyboardLink()
            }
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
                    const backward = event.key === Qt.Key_Backtab || (event.modifiers & Qt.ShiftModifier)
                    const next = currentLink() ? keyboardLink + (backward ? -1 : 1)
                                               : backward ? form.links.length - 1 : 0
                    const link = form.links[next]
                    if (link) {
                        keyboardLink = next
                        select(link.start, link.end)
                        event.accepted = true
                    } else {
                        clearKeyboardLink()
                    }
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    const link = currentLink()
                    if (link) {
                        Qt.openUrlExternally(link.href)
                        event.accepted = true
                    }
                }
            }
            HoverHandler {
                cursorShape: description.hoveredLink.length > 0 ? Qt.PointingHandCursor
                                                               : Qt.IBeamCursor
            }
        }
    }

    DialogCommandBar {
        id: commands
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        controlFont: form.controlFont
        definitions: [{ id: 0, text: form.okText, role: DialogCommand.AcceptRole }]
        onChosen: form.Window.window.close()
    }
}
