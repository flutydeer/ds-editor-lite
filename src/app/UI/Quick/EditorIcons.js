.pragma library

function source(glyph, tint, dpr, size = 16) {
    return "image://editor-icons/" + glyph + "/" + size + "/" + tint.toString().slice(1) + "/" + dpr
}
