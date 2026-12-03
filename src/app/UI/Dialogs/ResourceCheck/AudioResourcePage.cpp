#include "AudioResourcePage.h"

#include "Controller/AudioDecodingController.h"
#include "Controller/TrackController.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include "Modules/Audio/AudioContext.h"
#include "UI/Utils/AudioFilePicker.h"

#include <TalcsFormat/AbstractAudioFormatIO.h>
#include <QDataStream>
#include <QFileInfo>
#include <QFontMetrics>
#include <QIODevice>
#include <QJsonObject>

#include <algorithm>
#include <memory>

AudioResourcePage::AudioResourcePage(const QList<int> &missingClipIds,
                                     const QList<int> &unconfirmedClipIds, QWidget *parent)
    : QAbstractTableModel(parent), m_host(parent),
      m_headers{tr("File"), tr("Referenced by"), tr("Original location"), tr("Status")} {
    m_rows.reserve(missingClipIds.size() + unconfirmedClipIds.size());
    for (const auto clipId : missingClipIds)
        addRow(clipId, AudioClip::PathStatus::Missing);
    for (const auto clipId : unconfirmedClipIds)
        addRow(clipId, AudioClip::PathStatus::Unconfirmed);
}

int AudioResourcePage::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_rows.size());
}

int AudioResourcePage::columnCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant AudioResourcePage::data(const QModelIndex &index, int role) const {
    if (role != Qt::DisplayRole || !index.isValid())
        return {};
    const auto &row = m_rows.at(index.row());
    switch (index.column()) {
        case File:
            return row.file;
        case Reference:
            return row.reference;
        case Location:
            return row.location;
        case Status:
            return statusText(row.status);
        default:
            return {};
    }
}

QVariant AudioResourcePage::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
        return m_headers.value(section);
    return {};
}

QVariantList AudioResourcePage::columnWidths(const QFont &font) const {
    const QFontMetrics metrics(font);
    QVariantList widths;
    for (int column = 0; column < ColumnCount; ++column) {
        int width = metrics.horizontalAdvance(m_headers.at(column)) + 10;
        for (int row = 0; row < rowCount(); ++row)
            width = qMax(width, metrics.horizontalAdvance(data(index(row, column)).toString()) + 6);
        widths.append(width + (column == File ? 1 : 0));
    }
    return widths;
}

QString AudioResourcePage::statusText(AudioClip::PathStatus status) const {
    switch (status) {
        case AudioClip::PathStatus::Missing:
            return tr("Missing");
        case AudioClip::PathStatus::Unconfirmed:
            return tr("Matched by name, please confirm");
        case AudioClip::PathStatus::Normal:
            return tr("Resolved");
    }
    return {};
}

void AudioResourcePage::addRow(int clipId, AudioClip::PathStatus status) {
    Track *track = nullptr;
    auto *clip = qobject_cast<AudioClip *>(appModel->findClipById(clipId, track));
    if (!clip)
        return;

    const int row = int(m_rows.size());
    m_rows.append({clip, QFileInfo(clip->path()).fileName(),
                   tr("%1 (track %2)").arg(clip->name(), track ? track->name() : QString{}),
                   clip->path(), status});
    connect(clip, &AudioClip::pathChanged, this, [this, clip, row] {
        m_rows[row].location = clip->path();
        const auto cell = index(row, Location);
        emit dataChanged(cell, cell, {Qt::DisplayRole});
    });
    connect(clip, &AudioClip::pathStatusChanged, this, [this, row](AudioClip::PathStatus status) {
        m_rows[row].status = status;
        const auto cell = index(row, Status);
        emit dataChanged(cell, cell, {Qt::DisplayRole});
        if (row == m_selectedRow)
            emit actionsChanged();
    });
    connect(clip, &QObject::destroyed, this, &AudioResourcePage::actionsChanged);
}

bool AudioResourcePage::hasPendingIssues() const {
    return std::ranges::any_of(m_rows, [](const Row &row) {
        return row.status != AudioClip::PathStatus::Normal;
    });
}

const AudioResourcePage::Row *AudioResourcePage::selectedRow() const {
    return m_selectedRow >= 0 && m_selectedRow < rowCount() ? &m_rows.at(m_selectedRow) : nullptr;
}

bool AudioResourcePage::canRelink() const {
    const auto *row = selectedRow();
    return row && row->clip && row->status != AudioClip::PathStatus::Normal;
}

bool AudioResourcePage::canConfirm() const {
    const auto *row = selectedRow();
    return row && row->clip && row->status == AudioClip::PathStatus::Unconfirmed;
}

void AudioResourcePage::selectRow(int row) {
    if (m_selectedRow == row)
        return;
    m_selectedRow = row;
    emit actionsChanged();
}

void AudioResourcePage::relink() {
    if (!canRelink())
        return;
    const auto target = selectedRow()->clip;
    const auto clipId = target->id();
    const QPointer<AudioResourcePage> page(this);
    QString fileName;
    QVariant userData;
    QString entryClassName;
    std::unique_ptr<talcs::AbstractAudioFormatIO> format(AudioFilePicker::getOpenAudioFileIO(
        AudioContext::instance()->formatManager(), fileName, userData, entryClassName, m_host,
        tr("Select an Audio File"), QStringLiteral(".")));
    if (!format || !page || !target || appModel->findClipById(clipId) != target)
        return;

    QByteArray dataBuffer;
    QDataStream stream(&dataBuffer, QIODevice::WriteOnly);
    stream << userData;
    const QJsonObject workspace{
        {"userData",       QString::fromLatin1(dataBuffer.toBase64())},
        {"entryClassName", entryClassName                            },
    };
    trackController->onRelocateAudioClip(clipId, fileName, format.release(), workspace);

    // The manual relink is undoable. Nearby files are recovered only after their hashes match.
    if (target && target->pathStatus() == AudioClip::PathStatus::Normal && target->path() == fileName)
        audioDecodingController->resolveMissingClipsNear(fileName);
}

void AudioResourcePage::confirm() {
    if (canConfirm())
        TrackController::confirmAudioClipPath(selectedRow()->clip->id());
}
