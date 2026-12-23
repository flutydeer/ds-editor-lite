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
    Q_PROPERTY(int selectedTrackCount READ selectedTrackCount NOTIFY selectedTracksChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int currentTrack READ currentTrack WRITE setCurrentTrack NOTIFY currentTrackChanged)
    Q_PROPERTY(bool importTempo READ importTempo WRITE setImportTempo NOTIFY importTempoChanged)
    Q_PROPERTY(bool importTimeSignature READ importTimeSignature WRITE setImportTimeSignature
                   NOTIFY importTimeSignatureChanged)

public:
    void setTrackInfoList(const QList<MidiImportTrackInfo> &tracks);
    const QList<MidiImportTrackInfo> &trackInfoList() const;
    QList<int> selectedTracks() const;
    Qt::CheckState selectAllState() const;
    int selectedTrackCount() const;
    bool busy() const;
    void setBusy(bool enabled);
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

signals:
    void selectAllStateChanged();
    void selectedTracksChanged();
    void busyChanged();
    void currentTrackChanged();
    void importTempoChanged(bool enabled);
    void importTimeSignatureChanged(bool enabled);

protected:
    ProjectImportConfigPage(bool importTimeline, bool selectFirstTrack, QObject *parent);
    virtual QString decodeTrackName(const QByteArray &name) const;
    virtual QString decodeTrackLyrics(const MidiImportTrackInfo &track) const;
    void updateTrackTexts();

private:
    enum TrackRole {
        TrackNameRole = Qt::UserRole + 1,
        TrackDetailRole,
        TrackNoteCountRole,
        TrackAvailableRole,
        TrackCheckedRole,
        TrackLyricsRole,
        TrackNoteCountValueRole,
    };

    void updateTrackTextsCache();

    QList<MidiImportTrackInfo> m_tracks;
    QStringList m_trackNames;
    QStringList m_trackLyrics;
    QBitArray m_checked;
    int m_selectableCount = 0;
    int m_currentTrack = -1;
    bool m_importTempo;
    bool m_importTimeSignature;
    bool m_selectFirstTrack;
    bool m_busy = false;
};

#endif // DS_EDITOR_LITE_PROJECTIMPORTCONFIGPAGE_H
