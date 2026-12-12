.pragma library

function source(glyph, tint, dpr, size = 16) {
    return "image://editor-icons/" + glyph + "/" + size + "/" + tint.toString().slice(1) + "/" + dpr
}

function svg(glyph, tint, dpr, size = 16) {
    return source(glyph, tint, dpr, size) + "/svg"
}

function label(glyph, tint, dpr, size = 16) {
    return source(glyph, tint, dpr, size) + "/label"
}

function atPoint(glyph, tint, dpr, size, pixelX, pixelY) {
    function phase(pixel) {
        return Math.round((pixel - Math.round(pixel)) * 64) / 64
    }
    return source(glyph, tint, dpr, size) + "/point/" + phase(pixelX) + "/" + phase(pixelY)
}
