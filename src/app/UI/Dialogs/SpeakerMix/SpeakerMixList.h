#ifndef DS_EDITOR_LITE_SPEAKERMIXLIST_H
#define DS_EDITOR_LITE_SPEAKERMIXLIST_H

#include <QAbstractListModel>
#include <QColor>
#include <QList>

#include <lite/ProjectModel/Voice/SpeakerInfo.h>
#include "UI/Views/Common/RowReorder.h"

class SpeakerMixBar;

struct MixSpeaker {
    Q_GADGET
    Q_PROPERTY(QString sourceId MEMBER sourceId)
    Q_PROPERTY(QString name MEMBER name)
public:
    QString sourceId;
    QString name;

    bool operator==(const MixSpeaker &) const = default;
};

struct MixSpeakerChoice {
    Q_GADGET
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(bool available MEMBER available)
public:
    QString name;
    bool available = false;

    bool operator==(const MixSpeakerChoice &) const = default;
};

class SpeakerMixList : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QStringList labels READ getLabels NOTIFY sourcesChanged)
    Q_PROPERTY(QList<MixSpeaker> speakers READ speakers CONSTANT)
    Q_PROPERTY(RowReorder *reorder READ reorder CONSTANT)

public:
    SpeakerMixList(const QList<SpeakerInfo> &speakers, SpeakerMixBar &bar, QObject *parent);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QStringList getLabels() const;
    QVector<int> getValues() const;

    SpeakerMixBar *getMixBar() const {
        return m_bar;
    }

    const QList<MixSpeaker> &speakers() const {
        return m_speakers;
    }

    RowReorder *reorder() { return &m_reorder; }
    Q_INVOKABLE int speakerNameWidth(const QFont &font) const;
    Q_INVOKABLE bool navigateSource(int row, int key);
    void setSpeakers(const QStringList &ids, QVector<double> weights = {});
    void addSpeaker(const QString &id);
    void removeSpeaker(const QString &id);
    Q_INVOKABLE void replaceSource(int row, int option);
    Q_INVOKABLE void moveSource(int from, int insertion);
    Q_INVOKABLE void setBoundary(int row, double percent);
    Q_INVOKABLE void submitBoundary(int row, const QString &text);

signals:
    void sourcesChanged();
    void speakerChanged(const QString &oldName, const QString &newName);

private:
    enum Role { SpeakerId = Qt::UserRole + 1, Options, OptionIndex, SpeakerColor, Position };

    void refreshSources(const QVector<double> &weights);
    void notifyPositionsChanged();
    QColor speakerColor(const QString &id) const;

    SpeakerMixBar *m_bar;
    QList<SpeakerInfo> m_referenceSpeakers;
    int speakerIndex(const QString &id) const;
    QList<MixSpeaker> m_speakers;
    QStringList m_labels;
    RowReorder m_reorder;
};

#endif
