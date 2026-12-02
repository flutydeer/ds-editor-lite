#pragma once

class QQmlEngine;

// Installs image://editor-icons/<glyph>/<size>/<argb>/<dpr> for themed editor controls.
void installEditorQuickIcons(QQmlEngine &engine);
