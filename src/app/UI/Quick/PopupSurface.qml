pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import DsEditor.Controls
import DsEditor.Theme

ControlSurface {
    property T.Popup popup
    property real fallbackRadius: popup ? 6 : 0
    property var initialPosition: null
    property bool nativeFrame: popup && PopupWindowStyle.configureWindow(
        Window.window, popup.parent?.Window.window ?? null, fill, initialPosition)
    radius: nativeFrame ? 0 : fallbackRadius
    fill: Theme.surfacePopup
    stroke: nativeFrame ? "transparent" : Qt.tint(fill, Theme.controlBorderDefault)
}
