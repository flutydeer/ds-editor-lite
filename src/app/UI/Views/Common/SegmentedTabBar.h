#pragma once

#include <QQuickWidget>
#include <QStringListModel>

class QuickWidgetPresentation;

class SegmentedTabBar final : public QQuickWidget {
    Q_OBJECT
public:
    enum class Layout { Tabs, PanelHeader };
    explicit SegmentedTabBar(QWidget *parent = nullptr, Layout layout = Layout::Tabs);

    int addTab(const QString &text);
    int count() const;
    QString tabText(int index) const;
    void setTabText(int index, const QString &text);
    int currentIndex() const;
    void setCurrentIndex(int index);
    QRect tabRect(int index) const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const;

signals:
    void currentChanged(int index);

protected:
    void changeEvent(QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    void selectionChanged();

private:
    void updateAppearance();
    QQuickItem *tabAt(int index) const;
    QQuickItem *m_strip = nullptr;
    QuickWidgetPresentation *m_presentation = nullptr;
    QStringListModel m_tabs;
};
