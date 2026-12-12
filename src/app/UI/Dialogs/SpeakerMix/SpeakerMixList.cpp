#include "SpeakerMixList.h"
#include <algorithm>
#include "SpeakerMixBar.h"

#include "UI/Utils/SpeakerMixColorResolver.h"
#include "UI/Utils/SpeakerMixUtils.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include <QLocale>

#include <cmath>
#include <numeric>
#include <utility>

SpeakerMixList::SpeakerMixList(const QList<SpeakerInfo> &speakers, SpeakerMixBar &bar,
                               QObject *parent)
    : QAbstractListModel(parent), m_bar(&bar), m_referenceSpeakers(speakers) {
    bar.setDoubleValues({});
    const auto languages = UiLanguageManager::currentBcp47Candidates();
    for (const auto &speaker : speakers) {
        const auto &id = speaker.id();
        if (id.isEmpty() || speakerIndex(id) >= 0)
            continue;
        const auto name = speaker.name().isEmpty() ? id : speaker.displayName(languages);
        m_speakers.append(MixSpeaker{id, name});
    }
    connect(&bar, &SpeakerMixBar::valuesChanged, this, &SpeakerMixList::syncPositions);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this] { refreshSources(); });
}

int SpeakerMixList::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_labels.size());
}

QHash<int, QByteArray> SpeakerMixList::roleNames() const {
    return {
        {SpeakerId,    "speakerId"      },
        {Options,      "options"        },
        {OptionIndex,  "optionIndex"    },
        {SpeakerColor, "speakerColor"   },
        {Position,     "positionPercent"}
    };
}

QVariant SpeakerMixList::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const auto &id = m_labels.at(index.row());
    switch (role) {
        case SpeakerId:
            return id;
        case OptionIndex:
            return speakerIndex(id);
        case SpeakerColor:
            return speakerColor(id);
        case Position:
            return m_positions.value(index.row());
        case Options: {
            QList<MixSpeakerChoice> options;
            options.reserve(m_speakers.size());
            for (const auto &speaker : m_speakers) {
                const bool used = speaker.sourceId != id && m_labels.contains(speaker.sourceId);
                const auto label = used ? speaker.name + tr(" (used)") : speaker.name;
                options.append(MixSpeakerChoice{label, !used});
            }
            return QVariant::fromValue(options);
        }
        default:
            return {};
    }
}

QStringList SpeakerMixList::getLabels() const {
    return m_labels;
}

QVector<int> SpeakerMixList::getValues() const {
    return m_bar->getValues();
}

int SpeakerMixList::speakerIndex(const QString &id) const {
    const auto it = std::ranges::find(m_speakers, id, &MixSpeaker::sourceId);
    return it == m_speakers.cend() ? -1 : int(it - m_speakers.cbegin());
}

QColor SpeakerMixList::speakerColor(const QString &id) const {
    return SpeakerMixColorResolver::colorsForSpeaker(id, m_referenceSpeakers, speakerIndex(id))
        .accent;
}

void SpeakerMixList::refreshSources() {
    QStringList names;
    QVector<QColor> colors;
    for (const auto &id : std::as_const(m_labels)) {
        const int index = speakerIndex(id);
        names.append(index >= 0 ? m_speakers.at(index).name : id);
        colors.append(speakerColor(id));
    }
    m_bar->setLabels(names);
    m_bar->setSegmentColors(colors);
    if (rowCount())
        emit dataChanged(index(0), index(rowCount() - 1),
                         {SpeakerId, Options, OptionIndex, SpeakerColor});
    emit sourcesChanged();
}

void SpeakerMixList::syncPositions(const QVector<double> &values) {
    double cumulative = 0;
    m_positions.resize(values.size());
    for (int i = 0; i < values.size(); ++i) {
        m_positions[i] = cumulative;
        cumulative += values[i];
    }
    if (rowCount())
        emit dataChanged(index(0), index(rowCount() - 1), {Position});
}

void SpeakerMixList::setDoubleValues(const QVector<double> &values) {
    if (values.size() != rowCount())
        return;
    m_bar->setDoubleValues(values);
    syncPositions(m_bar->getDoubleValues());
}

void SpeakerMixList::setSpeakers(const QStringList &ids) {
    QStringList labels;
    for (const auto &id : ids) {
        if (speakerIndex(id) >= 0 && !labels.contains(id))
            labels.append(id);
    }
    if (labels.isEmpty() && !m_speakers.isEmpty())
        labels.append(m_speakers.first().sourceId);
    beginResetModel();
    m_labels = std::move(labels);
    m_positions.clear();
    endResetModel();
    const int n = rowCount();
    QVector<double> values(n);
    for (int i = 0; i < n; ++i)
        values[i] = 100 / n + (i < 100 % n ? 1 : 0);
    setDoubleValues(values);
    refreshSources();
}

void SpeakerMixList::addSpeaker(const QString &id) {
    if (speakerIndex(id) < 0 || m_labels.contains(id))
        return;
    auto values = m_bar->getDoubleValues();
    beginInsertRows({}, rowCount(), rowCount());
    m_labels.append(id);
    endInsertRows();
    const double newWeight = 100.0 / rowCount();
    const double total = std::accumulate(values.cbegin(), values.cend(), 0.0);
    for (double &value : values)
        value = total > 0 ? value * (100.0 - newWeight) / total : newWeight;
    values.append(newWeight);
    setDoubleValues(values);
    refreshSources();
}

void SpeakerMixList::removeSpeaker(const QString &id) {
    const int row = m_labels.indexOf(id);
    if (row < 0 || rowCount() < 2)
        return;
    auto values = m_bar->getDoubleValues();
    values.removeAt(row);
    const double remaining = std::accumulate(values.cbegin(), values.cend(), 0.0);
    if (remaining > 0) {
        for (double &value : values)
            value *= 100.0 / remaining;
    } else {
        values.first() = 100;
    }
    beginRemoveRows({}, row, row);
    m_labels.removeAt(row);
    endRemoveRows();
    setDoubleValues(values);
    refreshSources();
}

void SpeakerMixList::replaceSource(int row, int option) {
    if (row < 0 || row >= rowCount() || option < 0 || option >= m_speakers.size())
        return;
    const auto id = m_speakers.at(option).sourceId;
    if (m_labels.contains(id))
        return;
    const auto oldId = std::exchange(m_labels[row], id);
    refreshSources();
    emit speakerChanged(oldId, id);
}

void SpeakerMixList::moveSource(int from, int insertion) {
    if (from < 0 || from >= rowCount() || insertion < 0 || insertion > rowCount() ||
        insertion == from || insertion == from + 1)
        return;
    const int to = insertion > from ? insertion - 1 : insertion;
    auto values = m_bar->getDoubleValues();
    beginMoveRows({}, from, from, {}, insertion);
    m_labels.move(from, to);
    values.move(from, to);
    endMoveRows();
    setDoubleValues(values);
    refreshSources();
}

void SpeakerMixList::setBoundary(int row, double percent) {
    if (row <= 0 || row >= rowCount() || !std::isfinite(percent))
        return;
    setDoubleValues(
        SpeakerMixUtils::adjacentDragWeights(m_bar->getDoubleValues(), row - 1, percent, 100.0));
}

void SpeakerMixList::submitBoundary(int row, const QString &text) {
    bool valid = false;
    const double value = QLocale().toDouble(text.trimmed(), &valid);
    if (valid)
        setBoundary(row, value);
}
