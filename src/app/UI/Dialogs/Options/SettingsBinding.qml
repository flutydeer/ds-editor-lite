pragma ComponentBehavior: Bound
import QtQuick

// A native control can change its value even if the page rejects the edit or
// defers it for confirmation. Always read back the page value after submission.
Binding {
    id: binding
    signal requested(var proposed)
    property bool submitting: false
    when: !submitting
    restoreMode: Binding.RestoreNone

    function submit(proposed) {
        submitting = true
        try {
            requested(proposed)
        } finally {
            submitting = false
        }
    }
}
