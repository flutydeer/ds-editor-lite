pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.ScrollView {
    id: area
    // Keep the input adapter outside the content that ScrollView measures.
    readonly property DirectScrollInput scrolling: ScrollGesture {
        viewport: area.contentItem
    }
}
