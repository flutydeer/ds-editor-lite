.pragma library

// Follow live layout positions so a change of language or a different set of tools repositions the raster.
function screenOrigin(item, root, origin) {
    let x = origin.x
    let y = origin.y
    for (let child = item; child && child !== root; child = child.parent) {
        x += child.x
        y += child.y
    }
    return Qt.point(x, y)
}

function sceneOrigin(item) {
    return screenOrigin(item, null, Qt.point(0, 0))
}

// A form may wait until a control leaves the viewport before adding the reveal margin.
function revealControl(view, item, margin = 0, inset = margin) {
    const position = item.mapToItem(view.contentItem, 0, 0)
    function offset(current, size, content, start, extent) {
        if (start < current + inset)
            return Math.max(0, start - margin)
        if (start + extent > current + size - inset)
            return Math.min(Math.max(0, content - size), start + extent - size + margin)
        return current
    }
    if (view.contentWidth > view.width)
        view.contentX = offset(view.contentX, view.width, view.contentWidth, position.x, item.width)
    view.contentY = offset(view.contentY, view.height, view.contentHeight, position.y, item.height)
}

// Translate the scene coordinates to the declared raster origin.
function originOffset(root, windowOrigin) {
    const scene = sceneOrigin(root)
    return Qt.point(windowOrigin.x - scene.x, windowOrigin.y - scene.y)
}

// QQuickPaintedItem rounds its quad in logical units, then its texture in device pixels.
// Match that texel count so nearest sampling cannot drop or repeat part of a glyph.
function paintedTextureScale(extent, dpr) {
    const pixels = Math.round(extent) * dpr
    return pixels > 0 ? Math.round(pixels) / pixels : 1
}

// Keep the pixel phase of a fixed-width group as its enclosing edge moves.
function anchoredExtent(origin, extent, dpr) {
    dpr = Math.fround(dpr)
    return Math.round((origin + extent) * dpr) / dpr - origin
}

// The reference origin and each child texture can have different pixel phases.
function snapOffset(origin, root, dpr) {
    dpr = Math.fround(dpr)
    const x = (origin.x - root.x) * dpr
    const y = (origin.y - root.y) * dpr
    return Qt.point((Math.round(x) - x) / dpr, (Math.round(y) - y) / dpr)
}

function paintOffset(root, snap, dpr, alignToScenePixelCenters = false) {
    dpr = Math.fround(dpr)
    const x = root.x * dpr
    const y = root.y * dpr
    // A leading scene edge includes the pixel whose center lies on it.
    const pixelX = alignToScenePixelCenters ? Math.ceil(x - 0.5) : Math.round(x)
    const pixelY = alignToScenePixelCenters ? Math.ceil(y - 0.5) : Math.round(y)
    return Qt.point((x - pixelX) / dpr - snap.x, (y - pixelY) / dpr - snap.y)
}
