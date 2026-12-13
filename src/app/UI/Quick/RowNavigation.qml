pragma ComponentBehavior: Bound
import QtQuick

QtObject {
    required property Item view
    required property real rowHeight
    property int currentRow: view.currentIndex
    property int rowCount: view.count
    property bool startAtFirst: false
    property RowSearch search
    signal navigate(int row, int modifiers)

    function handle(event) {
        if (!rowCount)
            return
        const page = Math.max(1, Math.floor(view.height / rowHeight))
        let next = currentRow
        switch (event.key) {
        case Qt.Key_Home: next = 0; break
        case Qt.Key_End: next = rowCount - 1; break
        case Qt.Key_Up: --next; break
        case Qt.Key_Down: ++next; break
        case Qt.Key_PageUp: next -= page; break
        case Qt.Key_PageDown: next += page; break
        default:
            const match = search ? search.find(event, rowCount, currentRow) : -1
            if (match >= 0)
                navigate(match, event.modifiers)
            return
        }
        if (startAtFirst && currentRow < 0 && event.key !== Qt.Key_End)
            next = 0
        event.accepted = true
        navigate(Math.max(0, Math.min(rowCount - 1, next)), event.modifiers)
    }
}
