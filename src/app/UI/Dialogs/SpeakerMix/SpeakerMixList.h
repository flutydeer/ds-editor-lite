#ifndef DS_EDITOR_LITE_SPEAKERMIXLIST_H
#define DS_EDITOR_LITE_SPEAKERMIXLIST_H

#include <QAbstractListModel>
#include <QColor>
#include <QVariantList>

#include <lite/ProjectModel/Voice/SpeakerInfo.h>

class SpeakerMixBar;

class SpeakerMixList : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QStringList labels READ getLabels NOTIFY sourcesChanged)
    Q_PROPERTY(QVariantList speakers READ speakers CONSTANT)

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

    QVariantList speakers() const {
        return m_speakers;
    }

    void setDoubleValues(const QVector<double> &values);
    void setSpeakers(const QStringList &ids);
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

    void refreshSources();
    void syncPositions(const QVector<double> &values);
    QColor speakerColor(const QString &id) const;

    SpeakerMixBar *m_bar;
    QList<SpeakerInfo> m_referenceSpeakers;
    QVariantList m_speakers;
    QStringList m_ids;
    QStringList m_names;
    QStringList m_labels;
    QVector<double> m_positions;
};

#endif
