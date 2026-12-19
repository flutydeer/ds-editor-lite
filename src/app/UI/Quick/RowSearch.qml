pragma ComponentBehavior: Bound
import QtQuick

Timer {
    required property var model
    property string prefix
    interval: Qt.styleHints.keyboardInputInterval
    onTriggered: prefix = ""

    // Without a current row the first prefix match always wins.
    function find(event, count, currentRow = undefined) {
        if (!count || (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            || !event.text.length || event.text.charCodeAt(0) < 32)
            return -1
        event.accepted = true
        const text = event.text.toLocaleLowerCase()
        const cycle = currentRow !== undefined
        const repeated = cycle && prefix.length === 1 && prefix === text
        const start = cycle ? Math.max(0, currentRow + (prefix.length && !repeated ? 0 : 1)) % count : 0
        prefix = repeated ? text : prefix + text
        restart()
        if (typeof model.match === "function") {
            const matches = model.match(model.index(start, 0), Qt.DisplayRole, prefix)
            return matches.length ? matches[0].row : -1
        }
        for (let i = 0; i < count; ++i) {
            const row = (start + i) % count
            if (model[row].toLocaleLowerCase().startsWith(prefix))
                return row
        }
        return -1
    }
}
