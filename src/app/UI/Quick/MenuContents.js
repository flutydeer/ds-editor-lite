.pragma library

function remove(menu, item) {
    if (item.subMenu)
        menu.removeMenu(item.subMenu)
    else
        menu.removeItem(item)
}

function compatible(item, entry) {
    // Only MenuItem has a subMenu property. Qt owns the item for a cascade.
    if (!("subMenu" in item))
        return entry.separator
    return !entry.separator && !!item.subMenu === entry.hasChildren
}

function sync(menu, entries, createRow, createSubmenu, updateRow) {
    for (let i = 0; i < entries.length; ++i) {
        const entry = entries[i]
        const item = menu.itemAt(i)
        if (item && compatible(item, entry)) {
            updateRow(item, entry)
            continue
        }
        if (item)
            remove(menu, item)
        if (entry.hasChildren) {
            const submenu = createSubmenu(entry)
            if (submenu) {
                menu.insertMenu(i, submenu)
                updateRow(menu.itemAt(i), entry)
            }
        } else {
            menu.insertItem(i, createRow(entry))
        }
    }
    while (menu.count > entries.length)
        remove(menu, menu.itemAt(menu.count - 1))
}
