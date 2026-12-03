#pragma once

class QQmlEngine;

// Installs image://editor-icons/<glyph>/<size>/<argb>/<dpr> for action icons.
// Append /svg for exact-density artwork or /label for a screen-density pixmap label.
// /point/x/y draws the screen pixmap at a fractional device-pixel origin with one pixel of padding.
void installEditorQuickIcons(QQmlEngine &engine);
