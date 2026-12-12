#pragma once

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <lite/GUI/Controls/AdaptiveToolBarLayout.h>
#include <QKeySequence>
#include <QRect>
#include <QList>
#include <span>

namespace ClipToolBar {
    Q_NAMESPACE
    enum class Control { Name, Singer, Tool, Quantize, PageTurn };
    Q_ENUM_NS(Control)

    struct Entry {
        Control control;
        const char *name;
        const char *title;
        const char *glyph;
        int group, priority;
        ClipEditorGlobal::PianoRollEditMode mode = ClipEditorGlobal::Select;
        Qt::Key key = Qt::Key_unknown;
        const char *description = nullptr;
    };

    struct ControlSpec {
        Q_GADGET
        Q_PROPERTY(QString name MEMBER name)
        Q_PROPERTY(int kind MEMBER kind)
        Q_PROPERTY(QString glyph MEMBER glyph)
        Q_PROPERTY(int group MEMBER group)
        Q_PROPERTY(int mode MEMBER mode)
        Q_PROPERTY(QString title MEMBER title)
        Q_PROPERTY(QString description MEMBER description)
        Q_PROPERTY(QString key MEMBER key)
    public:
        QString name;
        int kind = 0;
        QString glyph;
        int group = 0;
        int mode = 0;
        QString title;
        QString description;
        QString key;

        bool operator==(const ControlSpec &) const = default;
    };

    struct Cell {
        Q_GADGET
        Q_PROPERTY(QRect box MEMBER box)
        Q_PROPERTY(bool applicable MEMBER applicable)
        Q_PROPERTY(bool overflow MEMBER overflow)
        Q_PROPERTY(bool roundLeft MEMBER roundLeft)
        Q_PROPERTY(bool roundRight MEMBER roundRight)
    public:
        QRect box;
        bool applicable = false;
        bool overflow = false;
        bool roundLeft = false;
        bool roundRight = false;

        bool operator==(const Cell &) const = default;
    };

    struct Group {
        Q_GADGET
        Q_PROPERTY(QRect box MEMBER box)
        Q_PROPERTY(bool hasInline MEMBER hasInline)
        Q_PROPERTY(bool hasMore MEMBER hasMore)
        Q_PROPERTY(QSize popupSize MEMBER popupSize)
    public:
        QRect box;
        bool hasInline = false;
        bool hasMore = false;
        QSize popupSize;

        bool operator==(const Group &) const = default;
    };

    struct Layout {
        Q_GADGET
        Q_PROPERTY(QList<ClipToolBar::Cell> cells MEMBER cells)
        Q_PROPERTY(QList<ClipToolBar::Group> groups MEMBER groups)
        Q_PROPERTY(int itemSpacing MEMBER itemSpacing)
        Q_PROPERTY(int fullWidth MEMBER fullWidth)
        Q_PROPERTY(int minWidth MEMBER minWidth)
    public:
        QList<ClipToolBar::Cell> cells;
        QList<ClipToolBar::Group> groups;
        int itemSpacing = 0;
        int fullWidth = 0;
        int minWidth = 0;

        bool operator==(const Layout &) const = default;
    };

    std::span<const Entry> entries();
    using Measurements = QList<AdaptiveToolBarLayout::Entry>;
    Measurements measure(bool hasClip, bool singing, int singerWidth, int quantizeWidth);
    Layout arrange(const Measurements &sizes, int width, int popupWidth, bool mirrored);
}
