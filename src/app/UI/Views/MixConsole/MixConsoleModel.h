#pragma once

#include "ChannelView.h"
#include <QAbstractListModel>
#include <QQuickItem>

class QuickInlineTextEdit;

class MixConsoleModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(ChannelView *master READ master CONSTANT)
public:
    explicit MixConsoleModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    ChannelView *master() const {
        return m_master;
    }

    Q_INVOKABLE ChannelView *channelAt(int index) const;
    Q_INVOKABLE void editValue(ChannelView *channel, bool pan, QQuickItem *root, QQuickItem *label);
    Q_INVOKABLE void repositionEditor();
    Q_INVOKABLE void finishEditing();
    void cancelEditing();
    void retranslate();

private:
    void resetChannels();
    void insertChannel(int index, Track *track);
    void removeChannel(int index);
    void moveChannel(int from, int to);
    ChannelView *makeChannel(Track *track);
    SingletonRegistry::Context m_context;
    ChannelView *m_master;
    QList<ChannelView *> m_tracks;
    QPointer<QuickInlineTextEdit> m_editor;
    QPointer<ChannelView> m_edited;
    QPointer<QQuickItem> m_editorRoot;
    bool m_editingPan = false;
};
