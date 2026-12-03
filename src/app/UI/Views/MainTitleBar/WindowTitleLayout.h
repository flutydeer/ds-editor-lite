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
    using QuickViews = std::array<QQuickWidget *, SectionCount>;
    WindowTitleLayout(QWidget &host, const TitleBarSections &plan, const Widgets &widgets);
    ~WindowTitleLayout() override;
    void setMenuShown(bool shown);
    void attachQuickPresentation(QQuickItem *parent, const QuickViews &views);
    [[nodiscard]] bool isQuickPresentationAttached() const { return m_attached; }
    [[nodiscard]] QQuickItem *slot(Section section) const { return m_slots[section]; }
    [[nodiscard]] QQuickItem *quickControl(Section section) const;
    QWidget *widgetHitRegion(Section section);
    void sync();
    QSize preferredSize() const;
    QSize minimumLayoutSize() const;
    QList<QRect> dividerRects() const;

private:
    struct Attachment {
        QPointer<QQuickWidget> view;
        QPointer<QQuickItem> widgetParent;
        QPointF widgetPosition;
        QSizePolicy widgetSizePolicy;
        bool widgetWasHidden = false;
        QQuickWidget::ResizeMode resizeMode = SizeRootObjectToView;
        void moveTo(QQuickWidget &source, QQuickItem &parent);
        void restore();
    };

    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeQuickPresentation();
    void restoreWidgetPresentation();
    void attachQuickViews(const QuickViews &views);
    std::array<QPointer<QWidget>, SectionCount> m_widgets;
    std::array<QPointer<QWidget>, SectionCount> m_hitRegions;
    std::array<QQuickItem *, SectionCount> m_slots{};
    std::array<Attachment, SectionCount> m_controls;
    Attachment m_barAttachment;
    QPointer<QQuickItem> m_quickParent;
    QList<QMetaObject::Connection> m_connections;
    QVariantMap m_hints;
    bool m_menuShown;
    bool m_attached = false;
    bool m_updating = false;
};
