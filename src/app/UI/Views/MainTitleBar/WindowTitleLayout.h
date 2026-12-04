#pragma once

#include <QPointer>
#include <QQuickWidget>
#include <QVariantMap>
#include <array>

struct TitleBarSections;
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

    using Widgets = std::array<QWidget *, SectionCount>;
    using QuickViews = std::array<QQuickWidget *, SectionCount>;
    WindowTitleLayout(QWidget &host, const TitleBarSections &plan, const Widgets &widgets,
                      const QuickViews &views);
    ~WindowTitleLayout() override;
    void setMenuShown(bool shown);
    void setCaptionTitle(const QString &title);
    void attachQuickPresentation(QQuickItem *parent);
    [[nodiscard]] QQuickItem *rootObject() const { return m_root; }
    [[nodiscard]] QQuickItem *slot(Section section) const { return m_slots[section]; }
    [[nodiscard]] QQuickItem *quickControl(Section section) const;
    void sync();
    QSize preferredSize() const;
    QSize minimumLayoutSize() const;
    QList<QRect> dividerRects() const;

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeQuickPresentation();
    QWidget &m_host;
    QQuickItem *m_root;
    std::array<QPointer<QWidget>, SectionCount> m_widgets;
    std::array<QQuickItem *, SectionCount> m_slots{};
    std::array<QPointer<QQuickItem>, SectionCount> m_controls;
    QPointer<QQuickItem> m_quickParent;
    QList<QMetaObject::Connection> m_connections;
    QVariantMap m_hints;
    bool m_menuShown;
    bool m_updating = false;
};
