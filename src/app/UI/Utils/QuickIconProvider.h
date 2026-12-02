#pragma once

class QQmlEngine;

// Installs image://editor-icons/<glyph>/<size>/<argb>/<dpr> for action icons.
// Append /svg for exact-density artwork or /label for a screen-density pixmap label.
void installEditorQuickIcons(QQmlEngine &engine);
