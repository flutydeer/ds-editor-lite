#ifndef TRACKLISTHEADERVIEW_H
#define TRACKLISTHEADERVIEW_H

#include <QObject>
#include <QVariantMap>

class QAction;
class QQuickItem;

class TrackListHeaderView final : public QObject {
    Q_OBJECT

public:
    explicit TrackListHeaderView(QObject *parent = nullptr);
    ~TrackListHeaderView() override;
    [[nodiscard]] QQuickItem *rootObject() const { return m_root; }
    [[nodiscard]] bool tempoLaneVisible() const;
    [[nodiscard]] bool timeSignatureLaneVisible() const;
    [[nodiscard]] bool timeLaneVisible() const;

signals:
    void tempoLaneToggled(bool visible);
    void timeSignatureLaneToggled(bool visible);
    void timeLaneToggled(bool visible);

private:
    void updateLabels();
    void refreshStyle();
    [[nodiscard]] QVariantMap colors() const;
    QAction *m_add;
    QAction *m_options;
    QAction *m_time;
    QAction *m_tempo;
    QAction *m_signature;
    QQuickItem *m_root = nullptr;
};

#endif // TRACKLISTHEADERVIEW_H
