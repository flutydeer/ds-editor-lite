#pragma once

#include <QPointer>
#include <QQuickWidget>
#include <QVariantMap>
#include <array>

struct TitleBarSections;
class QQuickItem;

class WindowTitleLayout final : public QQuickWidget {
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
    WindowTitleLayout(QWidget &host, const TitleBarSections &plan, const Widgets &widgets);
    ~WindowTitleLayout() override;
    void setMenuShown(bool shown);
    void sync();
    QSize preferredSize() const;
    QSize minimumLayoutSize() const;
    QList<QRect> dividerRects() const;

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    std::array<QPointer<QWidget>, SectionCount> m_widgets;
    std::array<QQuickItem *, SectionCount> m_slots{};
    QVariantMap m_hints;
    bool m_menuShown;
    bool m_updating = false;
};
