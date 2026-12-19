.pragma library

// Round a layout distance once, before placing the children that share it.
function aligned(distance, dpr) {
    return Math.round(distance * dpr) / dpr
}

// A smaller inset lets the control approach the edge before adding the reveal margin.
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
