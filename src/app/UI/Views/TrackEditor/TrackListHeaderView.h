#ifndef TRACKLISTHEADERVIEW_H
#define TRACKLISTHEADERVIEW_H

#include <QQuickWidget>

class QAction;
class ToolTipFilter;

class TrackListHeaderView final : public QQuickWidget {
    Q_OBJECT

public:
    explicit TrackListHeaderView(QWidget *parent = nullptr);
    [[nodiscard]] bool tempoLaneVisible() const;
    [[nodiscard]] bool timeSignatureLaneVisible() const;
    [[nodiscard]] bool timeLaneVisible() const;

signals:
    void tempoLaneToggled(bool visible);
    void timeSignatureLaneToggled(bool visible);
    void timeLaneToggled(bool visible);

private slots:
    void showHint(const QString &text);

private:
    void changeEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void updateLabels();
    [[nodiscard]] QVariantMap colors() const;
    QAction *m_add;
    QAction *m_options;
    QAction *m_time;
    QAction *m_tempo;
    QAction *m_signature;
    ToolTipFilter *m_hint;
};

#endif // TRACKLISTHEADERVIEW_H
