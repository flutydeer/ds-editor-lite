#pragma once

#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <QPointer>
#include <QQuickItem>

class LevelMeterItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(LevelMeterViewModel *viewModel READ viewModel WRITE bindTo NOTIFY viewModelChanged)
    Q_PROPERTY(qreal padding READ padding MEMBER m_padding NOTIFY metricsChanged)
    Q_PROPERTY(qreal clipIndicatorLength READ clipIndicatorLength CONSTANT)

public:
    using QQuickItem::QQuickItem;
    void bindTo(LevelMeterViewModel *model);
    LevelMeterViewModel *viewModel() const { return m_viewModel; }
    qreal padding() const { return m_padding; }
    qreal clipIndicatorLength() const { return 6; }
    Q_INVOKABLE QString gainText(qreal linear) const;

signals:
    void metricsChanged();
    void viewModelChanged();
    void clipResetRequested();

private:
    QPointer<LevelMeterViewModel> m_viewModel;
    qreal m_padding = 8;
};
