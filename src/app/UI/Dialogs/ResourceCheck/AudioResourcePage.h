#ifndef AUDIORESOURCEPAGE_H
#define AUDIORESOURCEPAGE_H

#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <QAbstractTableModel>
#include <QPointer>
#include <QStringList>

class QFont;
class QWindow;

class AudioResourcePage final : public QAbstractTableModel {
    Q_OBJECT
    Q_PROPERTY(bool canRelink READ canRelink NOTIFY actionsChanged)
    Q_PROPERTY(bool canConfirm READ canConfirm NOTIFY actionsChanged)

public:
    explicit AudioResourcePage(const QList<int> &missingClipIds,
                               const QList<int> &unconfirmedClipIds, QWindow *parent);

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    [[nodiscard]] bool hasPendingIssues() const;
    [[nodiscard]] bool canRelink() const;
    [[nodiscard]] bool canConfirm() const;

    Q_INVOKABLE QVariantList columnWidths(const QFont &font, int headerInsets, int cellInsets) const;
    Q_INVOKABLE void selectRow(int row);
    Q_INVOKABLE void relink();
    Q_INVOKABLE void confirm();

signals:
    void actionsChanged();

private:
    enum Column { File, Reference, Location, Status, ColumnCount };

    struct Row {
        QPointer<AudioClip> clip;
        QString file;
        QString reference;
        QString location;
        AudioClip::PathStatus status;
    };

    void addRow(int clipId, AudioClip::PathStatus status);
    QString statusText(AudioClip::PathStatus status) const;
    const Row *selectedRow() const;

    QWindow *const m_host;
    const QStringList m_headers;
    QList<Row> m_rows;
    int m_selectedRow = -1;
};

#endif // AUDIORESOURCEPAGE_H
