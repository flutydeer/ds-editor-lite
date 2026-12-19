#pragma once

#include "QuickMenu.h"
#include <QAction>
#include <QFont>
#include <QPointer>

struct ApplicationMenuRow {
    Q_GADGET
    Q_PROPERTY(QAction *command READ action)
    Q_PROPERTY(QuickMenu *children READ submenu)
    Q_PROPERTY(bool hasChildren READ hasChildren)
    Q_PROPERTY(bool separator MEMBER separator)
    Q_PROPERTY(QString shortcut MEMBER shortcut)
    Q_PROPERTY(int height MEMBER height)
    Q_PROPERTY(int textInset MEMBER textInset)
    Q_PROPERTY(int shortcutLeft MEMBER shortcutLeft)
    Q_PROPERTY(QString icon MEMBER icon)
    Q_PROPERTY(QFont font MEMBER font)
public:
    QPointer<QAction> command;
    QPointer<QuickMenu> children;
    bool separator = false;
    QString shortcut;
    int height = 0;
    int textInset = 0;
    int shortcutLeft = 0;
    QString icon;
    QFont font;

    // Keep the action text observable in QML while measuring only the label in the first column.
    Q_INVOKABLE static QString labelFor(const QString &text) {
        return text.section(u'\t', 0, 0);
    }

    QAction *action() const { return command; }
    QuickMenu *submenu() const { return children; }
    bool hasChildren() const { return !children.isNull(); }
    bool operator==(const ApplicationMenuRow &) const = default;
};

struct ApplicationMenuSpec {
    Q_GADGET
    Q_PROPERTY(int width MEMBER width)
    Q_PROPERTY(int height MEMBER height)
    Q_PROPERTY(int inset MEMBER inset)
    Q_PROPERTY(bool mnemonics MEMBER mnemonics)
    Q_PROPERTY(QList<ApplicationMenuRow> rows MEMBER rows)
public:
    int width = 0;
    int height = 0;
    int inset = 0;
    bool mnemonics = false;
    QList<ApplicationMenuRow> rows;

    bool operator==(const ApplicationMenuSpec &) const = default;
};

ApplicationMenuSpec applicationMenuSpec(QuickMenu &menu, qreal dpr, const QFont &font);
