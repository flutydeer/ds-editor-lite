pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: host
    objectName: "editorPopupHost"
    visible: false
    width: 0
    height: 0
    property Item form: null
    property Item ownerRoot: null
    property point desiredPosition: Qt.point(0, 0)
    property int edgeMargin: 8
    readonly property alias popupVisible: popup.visible
    readonly property alias popupOpened: popup.opened

    signal opened()
    signal closed()
    signal escapePressed()
    signal visibilityChanged()

    function open() { popup.open() }
    function close() { popup.close() }

    onFormChanged: {
        if (!form)
            return
        form.parent = formHost
        form.anchors.fill = formHost
    }

    Basic.Popup {
        id: popup
        parent: host.ownerRoot
        popupType: Basic.Popup.Item
        focus: true
        modal: false
        dim: false
        padding: 0
        margins: 0
        closePolicy: Basic.Popup.CloseOnPressOutside
        transformOrigin: Item.TopLeft
        implicitWidth: formHost.implicitWidth
        implicitHeight: formHost.implicitHeight
        width: Math.min(Math.ceil(implicitWidth),
                        Math.max(0, host.ownerRoot
                                 ? host.ownerRoot.width - 2 * host.edgeMargin : implicitWidth))
        height: Math.min(Math.ceil(implicitHeight),
                         Math.max(0, host.ownerRoot
                                  ? host.ownerRoot.height - 2 * host.edgeMargin : implicitHeight))
        x: {
            const minimum = host.edgeMargin
            const maximum = host.ownerRoot
                ? Math.max(minimum, host.ownerRoot.width - width - host.edgeMargin) : minimum
            return Math.max(minimum, Math.min(host.desiredPosition.x, maximum))
        }
        y: {
            const minimum = host.edgeMargin
            const maximum = host.ownerRoot
                ? Math.max(minimum, host.ownerRoot.height - height - host.edgeMargin) : minimum
            return Math.max(minimum, Math.min(host.desiredPosition.y, maximum))
        }
        contentItem: FocusScope {
            id: formHost
            // Keep Escape on the form even before a child control takes focus.
            focus: true
            implicitWidth: host.form ? host.form.implicitWidth : 0
            implicitHeight: host.form ? host.form.implicitHeight : 0
            Keys.onEscapePressed: (event) => {
                host.escapePressed()
                event.accepted = true
            }
        }
        background: Item {}
        enter: Transition {
            NumberAnimation {
                property: "opacity"; from: 0; to: 1
                duration: Math.round(120 * PopupWindowStyle.motionScale)
                easing.type: Easing.OutCubic
            }
        }
        onAboutToShow: PopupWindowStyle.watchPopup(popup)
        onVisibleChanged: host.visibilityChanged()
        onOpened: host.opened()
        onClosed: {
            PopupWindowStyle.unwatchPopup(popup)
            host.closed()
        }
    }
}
