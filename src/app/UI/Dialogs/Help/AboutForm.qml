pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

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
    readonly property point origin: Geometry.screenOrigin(form, form.Window.contentItem, Qt.point(0, 0))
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

    PixelAlignedImage {
        id: icon
        visible: form.iconSize.width > 0
        anchors.top: parent.top
        anchors.topMargin: 12
        anchors.horizontalCenter: parent.horizontalCenter
        width: form.iconSize.width
        height: visible ? form.iconSize.height : 0
        source: form.iconSource
        originRoot: form
        rootOrigin: form.origin
    }

    Basic.ScrollView {
        id: scroll
        anchors.top: icon.bottom
        anchors.topMargin: icon.visible ? 12 : 0
        anchors.bottom: commands.top
        anchors.bottomMargin: 12
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        contentWidth: availableWidth
        clip: true
        Basic.ScrollBar.horizontal.policy: Basic.ScrollBar.AlwaysOff

        Basic.TextArea {
            id: description
            focus: true
            objectName: "aboutDescription"
            width: scroll.availableWidth
            padding: 0
            leftPadding: 0
            background: null
            text: form.html
            font: form.controlFont
            color: Theme.textPrimary
            selectionColor: Theme.selectionTextFill
            selectedTextColor: Theme.selectionText
            renderType: Text.NativeRendering
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.WordWrap
            readOnly: true
            selectByMouse: true
            TextEditContext {
                id: editContext
                editor: description
                onFocusLost: description.clearKeyboardLink()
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
        originRoot: form
        rootOrigin: form.origin
        definitions: [{ id: 0, text: form.okText, role: Basic.DialogButtonBox.AcceptRole }]
        onChosen: form.Window.window.close()
    }
}
