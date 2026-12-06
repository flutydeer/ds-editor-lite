#include "MixConsoleModel.h"
#include "AppContext.h"
#include "UI/Controls/LevelMeterManager.h"
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <utility>

namespace {
    QRectF valueEditorRect(const QQuickItem &viewport) {
        // The input can exceed the compact label at its right and lower edges.
        const QSizeF margin(1, 1);
        return {QPointF(1, 1), (viewport.size() - margin).expandedTo(QSizeF(40, 20))};
    }
}

MixConsoleModel::MixConsoleModel(QObject *parent)
    : QAbstractListModel(parent), m_context(SingletonRegistry::current()),
      m_master(new ChannelView(nullptr, this)) {
    resetChannels();
    connect(appModel, &AppModel::modelChanged, this, &MixConsoleModel::resetChannels);
    connect(appModel, &AppModel::trackChanged, this,
            [this](AppModel::TrackChangeType type, qsizetype index, Track *track) {
                if (type == AppModel::Insert)
                    insertChannel(index, track);
                else if (type == AppModel::Remove)
                    removeChannel(index);
            });
    connect(appModel, &AppModel::trackMoved, this, &MixConsoleModel::moveChannel);
    connect(appModel, &AppModel::masterControlChanged, m_master, &ChannelView::setControl);
    retranslate();
}

int MixConsoleModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_tracks.size();
}

QVariant MixConsoleModel::data(const QModelIndex &index, int role) const {
    if (role != Qt::UserRole || !index.isValid() || index.column() != 0)
        return {};
    return QVariant::fromValue(channelAt(index.row()));
}

QHash<int, QByteArray> MixConsoleModel::roleNames() const {
    return {
        {Qt::UserRole, "channel"}
    };
}

ChannelView *MixConsoleModel::channelAt(int index) const {
    return m_tracks.value(index);
}

ChannelView *MixConsoleModel::makeChannel(Track *track) {
    const SingletonRegistry::Scope scope(m_context);
    auto *channel = new ChannelView(track, this);
    if (auto *meters = AppContext::instance<LevelMeterManager>())
        channel->setLevels(meters->viewModelForTrack(track));
    return channel;
}

void MixConsoleModel::resetChannels() {
    const SingletonRegistry::Scope scope(m_context);
    cancelEditing();
    beginResetModel();
    const auto old = std::exchange(m_tracks, {});
    for (auto *track : appModel->tracks())
        m_tracks.append(makeChannel(track));
    endResetModel();
    qDeleteAll(old);
    m_master->setControl(appModel->masterControl());
    if (auto *meters = AppContext::instance<LevelMeterManager>())
        m_master->setLevels(meters->masterViewModel());
}

void MixConsoleModel::insertChannel(int index, Track *track) {
    if (index < 0 || index > m_tracks.size() || !track)
        return;
    beginInsertRows({}, index, index);
    m_tracks.insert(index, makeChannel(track));
    endInsertRows();
}

void MixConsoleModel::removeChannel(int index) {
    auto *channel = channelAt(index);
    if (!channel)
        return;
    if (channel == m_edited)
        cancelEditing();
    beginRemoveRows({}, index, index);
    m_tracks.removeAt(index);
    endRemoveRows();
    delete channel;
}

void MixConsoleModel::moveChannel(int from, int to) {
    if (!channelAt(from) || !channelAt(to) || from == to)
        return;
    if (beginMoveRows({}, from, from, {}, to > from ? to + 1 : to)) {
        m_tracks.move(from, to);
        endMoveRows();
    }
}

void MixConsoleModel::editValue(ChannelView *channel, bool pan, QQuickItem *root,
                                QQuickItem *label) {
    if (!channel || !root || !label)
        return;
    const SingletonRegistry::Scope scope(m_context);
    finishEditing();
    if (m_editorRoot != label || !m_editor) {
        delete m_editor.data();
        m_editorRoot = label;
        m_editor = new QuickInlineTextEdit(label);
        connect(m_editor, &QuickInlineTextEdit::textSubmitted, this, [this](const QString &text) {
            const auto target = m_edited;
            m_edited.clear();
            if (target)
                target->submitValue(m_editingPan, text);
        });
        connect(m_editor, &QuickInlineTextEdit::editCancelled, this, [this] { m_edited.clear(); });
    }
    const auto *theme = ThemeManager::instance();
    QuickInlineTextEdit::Style style{theme->semanticColor(QStringLiteral("text.primary")),
                                     theme->semanticColor(QStringLiteral("surface.input")),
                                     theme->semanticColor(QStringLiteral("border.focus")),
                                     theme->semanticColor(QStringLiteral("selection.textFill")),
                                     theme->semanticColor(QStringLiteral("selection.text"))};
    style.fullBorder = true;
    style.horizontalPadding = 0;
    style.horizontalAlignment = Qt::AlignHCenter;
    style.accessibleName = pan ? QCoreApplication::translate("ChannelView", "Pan")
                               : QCoreApplication::translate("ChannelView", "Gain");
    m_edited = channel;
    m_editingPan = pan;
    const auto rect = valueEditorRect(*label);
    const auto text = pan ? channel->panText(channel->pan()) : channel->gainText(channel->gain());
    if (!m_editor->showAt(rect, text, root->property("controlFont").value<QFont>(), style))
        cancelEditing();
}

void MixConsoleModel::repositionEditor() {
    if (m_editor && m_editor->isEditing() && m_editorRoot)
        m_editor->setGeometry(valueEditorRect(*m_editorRoot));
}

void MixConsoleModel::finishEditing() {
    if (m_editor && m_editor->isEditing())
        m_editor->submit();
}

void MixConsoleModel::cancelEditing() {
    if (m_editor && m_editor->isEditing())
        m_editor->cancel();
    m_edited.clear();
}

void MixConsoleModel::retranslate() {
    m_master->setName(QCoreApplication::translate("MixConsoleView", "Master"));
}
