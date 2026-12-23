#include "ProjectImportConfigPage.h"

#include <QFontMetrics>
#include <QLocale>

ProjectImportConfigPage::ProjectImportConfigPage(bool importTimeline, bool selectFirstTrack,
                                                 QObject *parent)
    : QAbstractListModel(parent), m_importTempo(importTimeline),
      m_importTimeSignature(importTimeline), m_selectFirstTrack(selectFirstTrack) {
}

void ProjectImportConfigPage::setTrackInfoList(const QList<MidiImportTrackInfo> &tracks) {
    const auto previousState = selectAllState();
    const auto previousSelection = selectedTracks();
    beginResetModel();
    m_tracks = tracks;
    updateTrackTextsCache();
    m_checked = QBitArray(tracks.size());
    m_selectableCount = 0;
    for (int row = 0; row < tracks.size(); ++row) {
        const auto &track = tracks.at(row);
        if (track.disabled)
            continue;
        ++m_selectableCount;
        m_checked.setBit(row, track.selectedByDefault);
    }
    m_currentTrack = m_selectFirstTrack && !m_tracks.isEmpty() ? 0 : -1;
    endResetModel();
    if (previousState != selectAllState())
        emit selectAllStateChanged();
    if (previousSelection != selectedTracks())
        emit selectedTracksChanged();
    emit currentTrackChanged();
}

const QList<MidiImportTrackInfo> &ProjectImportConfigPage::trackInfoList() const {
    return m_tracks;
}

QList<int> ProjectImportConfigPage::selectedTracks() const {
    QList<int> selected;
    for (int row = 0; row < m_checked.size(); ++row) {
        if (m_checked.testBit(row))
            selected.append(row);
    }
    return selected;
}

int ProjectImportConfigPage::selectedTrackCount() const {
    return m_checked.count(true);
}

bool ProjectImportConfigPage::busy() const {
    return m_busy;
}

void ProjectImportConfigPage::setBusy(bool enabled) {
    if (m_busy == enabled)
        return;
    m_busy = enabled;
    emit busyChanged();
}

Qt::CheckState ProjectImportConfigPage::selectAllState() const {
    const auto checked = m_checked.count(true);
    if (checked == 0)
        return Qt::Unchecked;
    return checked == m_selectableCount ? Qt::Checked : Qt::PartiallyChecked;
}

int ProjectImportConfigPage::currentTrack() const {
    return m_currentTrack;
}

void ProjectImportConfigPage::setCurrentTrack(int row) {
    if (row < -1 || row >= m_tracks.size() || row == m_currentTrack)
        return;
    m_currentTrack = row;
    emit currentTrackChanged();
}

bool ProjectImportConfigPage::importTempo() const {
    return m_importTempo;
}

void ProjectImportConfigPage::setImportTempo(bool enabled) {
    if (m_importTempo == enabled)
        return;
    m_importTempo = enabled;
    emit importTempoChanged(enabled);
}

bool ProjectImportConfigPage::importTimeSignature() const {
    return m_importTimeSignature;
}

void ProjectImportConfigPage::setImportTimeSignature(bool enabled) {
    if (m_importTimeSignature == enabled)
        return;
    m_importTimeSignature = enabled;
    emit importTimeSignatureChanged(enabled);
}

int ProjectImportConfigPage::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_tracks.size());
}

QVariant ProjectImportConfigPage::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_tracks.size())
        return {};
    const auto &track = m_tracks.at(index.row());
    switch (role) {
        case Qt::DisplayRole:
        case TrackNameRole:
            return m_trackNames.at(index.row());
        case TrackDetailRole:
            return track.rangeText;
        case TrackNoteCountRole:
            return QLocale().toString(track.noteCount);
        case TrackNoteCountValueRole:
            return track.noteCount;
        case TrackAvailableRole:
            return !track.disabled;
        case TrackCheckedRole:
            return m_checked.testBit(index.row());
        case TrackLyricsRole:
            return m_trackLyrics.at(index.row());
        default:
            return {};
    }
}

QHash<int, QByteArray> ProjectImportConfigPage::roleNames() const {
    return {{TrackNameRole, "trackName"},
            {TrackDetailRole, "trackDetail"},
            {TrackNoteCountRole, "trackNoteCount"},
            {TrackAvailableRole, "trackAvailable"},
            {TrackCheckedRole, "trackChecked"},
            {TrackLyricsRole, "trackLyrics"},
            {TrackNoteCountValueRole, "trackNoteCountValue"}};
}

void ProjectImportConfigPage::toggleTrack(int row) {
    if (row < 0 || row >= m_tracks.size() || m_tracks.at(row).disabled)
        return;
    const auto previousState = selectAllState();
    m_checked.toggleBit(row);
    emit dataChanged(index(row, 0), index(row, 0), {TrackCheckedRole});
    if (previousState != selectAllState())
        emit selectAllStateChanged();
    emit selectedTracksChanged();
}

void ProjectImportConfigPage::toggleAllTracks() {
    if (m_selectableCount == 0)
        return;
    const bool checked = selectAllState() != Qt::Checked;
    for (int row = 0; row < m_tracks.size(); ++row)
        m_checked.setBit(row, checked && !m_tracks.at(row).disabled);
    emit dataChanged(index(0, 0), index(rowCount() - 1, 0), {TrackCheckedRole});
    emit selectAllStateChanged();
    emit selectedTracksChanged();
}

int ProjectImportConfigPage::trackDetailWidth(const QFont &font, const QString &heading) const {
    const QFontMetrics metrics(font);
    int width = metrics.horizontalAdvance(heading);
    for (const auto &track : m_tracks)
        width = qMax(width, metrics.horizontalAdvance(track.rangeText));
    return width;
}

QString ProjectImportConfigPage::decodeTrackName(const QByteArray &name) const {
    return QString::fromUtf8(name);
}

QString ProjectImportConfigPage::decodeTrackLyrics(const MidiImportTrackInfo &track) const {
    Q_UNUSED(track)
    return {};
}

void ProjectImportConfigPage::updateTrackTexts() {
    updateTrackTextsCache();
    if (!m_tracks.isEmpty())
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0),
                         {Qt::DisplayRole, TrackNameRole, TrackLyricsRole});
}

void ProjectImportConfigPage::updateTrackTextsCache() {
    m_trackNames.clear();
    m_trackLyrics.clear();
    m_trackNames.reserve(m_tracks.size());
    m_trackLyrics.reserve(m_tracks.size());
    for (const auto &track : m_tracks) {
        m_trackNames.append(decodeTrackName(track.name));
        m_trackLyrics.append(decodeTrackLyrics(track));
    }
}
