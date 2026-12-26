pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import DsEditor.Controls
import DsEditor.Theme

ControlSurface {
    id: frame
    property T.Popup popup
    property real fallbackRadius: popup ? 6 : 0
    property var initialPosition: null
    property int profile: PopupWindowStyle.Standard
    // An unattached native popup has no client-side border to lay out.
    readonly property bool nativeFrame: popup && Window.window ? PopupWindowStyle.configureWindow(
        Window.window, popup.parent?.Window.window ?? null, Theme.surfacePopup, initialPosition, profile)
        : PopupWindowStyle.usesNativeFrame(Theme.surfacePopup)
    readonly property bool selector: profile === PopupWindowStyle.ParameterSelector
    radius: nativeFrame && !selector ? 0 : fallbackRadius
    fill: nativeFrame && !selector ? "transparent" : Theme.surfacePopup
    stroke: nativeFrame ? "transparent"
          : selector ? Theme.controlBorderDefault : Qt.tint(fill, Theme.controlBorderDefault)

    ScreenRoot {
        anchors.fill: parent
        z: -1
        visible: !frame.popup || frame.nativeFrame
    }
}
