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

// The host texture and each child texture are positioned on separate pixel grids.
function snapOffset(origin, root, dpr) {
    dpr = Math.fround(dpr)
    const x = (origin.x - root.x) * dpr
    const y = (origin.y - root.y) * dpr
    return Qt.point((Math.round(x) - x) / dpr, (Math.round(y) - y) / dpr)
}

function paintOffset(root, snap, dpr) {
    dpr = Math.fround(dpr)
    const x = root.x * dpr
    const y = root.y * dpr
    return Qt.point((x - Math.round(x)) / dpr - snap.x, (y - Math.round(y)) / dpr - snap.y)
}
