pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import DsEditor.Controls

Rectangle {
    required property T.Popup popup
    property real fallbackRadius: 6
    property var initialPosition: null
    readonly property bool nativeFrame: PopupWindowStyle.configureWindow(
        Window.window, popup && popup.parent ? popup.parent.Window.window : null, color, initialPosition)
    radius: nativeFrame ? 0 : fallbackRadius
    border.width: nativeFrame ? 0 : 1
}
