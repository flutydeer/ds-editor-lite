#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <array>

struct TitleBarSections;
class QFont;
class QQuickItem;

class WindowTitleLayout final : public QObject {
public:
    enum Section {
        Traffic,
        Menu,
        Selector,
        Caption,
        Actions,
        Playback,
        Minimize,
        Maximize,
        Close,
        SectionCount
    };

    WindowTitleLayout(QObject &owner, const TitleBarSections &plan);
    QQuickItem *createMenuStrip(QObject *controller);
    void mountControl(Section section, QQuickItem &control);
    void setMenuShown(bool shown);
    void setCaptionTitle(const QString &title);
    void setCaptionFont(const QFont &font);
    void attachQuickPresentation(QQuickItem *parent);

    [[nodiscard]] QQuickItem *rootObject() const { return m_root; }
    [[nodiscard]] QQuickItem *slot(Section section) const { return m_slots[section]; }
    [[nodiscard]] QQuickItem *quickControl(Section section) const;
    [[nodiscard]] QSize preferredSize() const;
    [[nodiscard]] QSize minimumLayoutSize() const;
    [[nodiscard]] QList<QRect> dividerRects() const;

private:
    void resizeQuickPresentation();
    QQuickItem *m_root;
    std::array<QQuickItem *, SectionCount> m_slots{};
    QPointer<QQuickItem> m_quickParent;
    QList<QMetaObject::Connection> m_connections;
};
