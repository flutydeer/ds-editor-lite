.pragma library

// Standard Qt strings are supplied by the qtbase catalog merged at build time.
function button(source) { return qsTranslate("QPlatformTheme", source) }
function lineEdit(source) { return qsTranslate("QLineEdit", source) }
function fileDialog(source) { return qsTranslate("QFileDialog", source) }
