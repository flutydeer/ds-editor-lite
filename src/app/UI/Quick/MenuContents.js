.pragma library

function replace(menu, entries, createRow, createSubmenu, bindSubmenuRow) {
    while (menu.count > 0) {
        const item = menu.itemAt(menu.count - 1)
        if (item.subMenu)
            menu.removeMenu(item.subMenu)
        else
            menu.removeItem(item)
    }
    for (const entry of entries) {
        if (entry.children != null) {
            const submenu = createSubmenu(entry)
            if (submenu) {
                menu.addMenu(submenu)
                if (bindSubmenuRow)
                    bindSubmenuRow(menu.itemAt(menu.count - 1), entry)
            }
        } else {
            menu.addItem(createRow(entry))
        }
    }
}
