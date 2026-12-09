pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ScrollView {
    id: area
    required property var colors
    property real minimumContentWidth: 0
    // The enclosing layout sets the viewport size independently of the scrollable content.
    implicitWidth: 0
    implicitHeight: 0
    contentWidth: Math.max(availableWidth, minimumContentWidth)
    // Changing the viewport width can rewrap the text and publish a new content height.
    Binding on rightPadding {
        value: verticalBar.gutter
        delayed: true
    }
    bottomPadding: horizontalBar.gutter
    clip: true
    Basic.ScrollBar.vertical: ScrollAreaBar {
        id: verticalBar
        viewport: area.contentItem
        colors: area.colors
        needed: area.contentHeight > area.height - (area.minimumContentWidth > area.width ? horizontalBar.extent : 0)
    }
    Basic.ScrollBar.horizontal: ScrollAreaBar {
        id: horizontalBar
        viewport: area.contentItem
        colors: area.colors
        needed: area.minimumContentWidth > area.availableWidth
    }
}
