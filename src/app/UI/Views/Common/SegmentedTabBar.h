#pragma once

#include <QQuickWidget>
#include <QStringListModel>

void setSegmentedTabColors(QQuickItem &tabs, const QPalette &palette, bool popup);

class SegmentedTabBar final : public QQuickWidget {
    Q_OBJECT
public:
    explicit SegmentedTabBar(QWidget *parent = nullptr);

    int addTab(const QString &text);
    int count() const;
    QString tabText(int index) const;
    void setTabText(int index, const QString &text);
    int currentIndex() const;
    void setCurrentIndex(int index);
    QRect tabRect(int index) const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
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
    QStringListModel m_tabs;
};
