#ifndef DS_EDITOR_LITE_PROJECTIMPORTCONFIGPAGE_H
#define DS_EDITOR_LITE_PROJECTIMPORTCONFIGPAGE_H

#include <lite/ProjectConverters/MidiConverter.h>

#include <QAbstractListModel>
#include <QBitArray>
#include <QFont>
#include <QStringList>

class ProjectImportConfigPage : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(Qt::CheckState selectAllState READ selectAllState NOTIFY selectAllStateChanged)
    Q_PROPERTY(int currentTrack READ currentTrack WRITE setCurrentTrack NOTIFY currentTrackChanged)
    Q_PROPERTY(bool importTempo READ importTempo WRITE setImportTempo NOTIFY importTempoChanged)
    Q_PROPERTY(bool importTimeSignature READ importTimeSignature WRITE setImportTimeSignature
                   NOTIFY importTimeSignatureChanged)

public:
    void setTrackInfoList(const QList<MidiImportTrackInfo> &tracks);
    const QList<MidiImportTrackInfo> &trackInfoList() const;
    QList<int> selectedTracks() const;
    Qt::CheckState selectAllState() const;
    int currentTrack() const;
    void setCurrentTrack(int row);

    bool importTempo() const;
    void setImportTempo(bool enabled);
    bool importTimeSignature() const;
    void setImportTimeSignature(bool enabled);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void toggleTrack(int row);
    Q_INVOKABLE void toggleAllTracks();
    Q_INVOKABLE int trackDetailWidth(const QFont &font, const QString &heading) const;
    Q_INVOKABLE int findTrack(const QString &prefix, int startRow) const;

signals:
    void selectAllStateChanged();
    void selectedTracksChanged();
    void currentTrackChanged();
    void importTempoChanged(bool enabled);
    void importTimeSignatureChanged(bool enabled);

protected:
    ProjectImportConfigPage(bool importTimeline, bool selectFirstTrack, QObject *parent);
    virtual QString decodeTrackName(const QByteArray &name) const;
    void updateTrackNames();

private:
    enum TrackRole {
        TrackNameRole = Qt::UserRole + 1,
        TrackDetailRole,
        TrackNoteCountRole,
        TrackAvailableRole,
        TrackCheckedRole,
    };

    void updateTrackNamesCache();

    QList<MidiImportTrackInfo> m_tracks;
    QStringList m_trackNames;
    QBitArray m_checked;
    int m_selectableCount = 0;
    int m_currentTrack = -1;
    bool m_importTempo;
    bool m_importTimeSignature;
    bool m_selectFirstTrack;
};

#endif // DS_EDITOR_LITE_PROJECTIMPORTCONFIGPAGE_H
