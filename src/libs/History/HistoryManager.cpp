#include "HistoryManager.h"
#include "HistoryManager_p.h"

#include <QDebug>

#include "ActionSequence.h"

#include <utility>

HistoryManager::HistoryManager(QObject *parent)
    : QObject(parent), d_ptr(new HistoryManagerPrivate) {
    Q_D(HistoryManager);
    d->q_ptr = this;
}

HistoryManager::~HistoryManager() {
    delete d_ptr;
}

LITE_SINGLETON_IMPLEMENT_INSTANCE(HistoryManager)

void HistoryManager::undo() {
    Q_D(HistoryManager);
    if (!canUndo())
        return;

    auto seq = std::move(d->m_undoStack.back());
    d->m_undoStack.pop_back();
    seq->undo();
    d->m_redoStack.push_back(std::move(seq));

    emit undoRedoChanged(canUndo(), undoActionName(), canRedo(), redoActionName());
}

void HistoryManager::redo() {
    Q_D(HistoryManager);
    if (!canRedo())
        return;

    auto seq = std::move(d->m_redoStack.back());
    d->m_redoStack.pop_back();
    seq->execute();
    d->m_undoStack.push_back(std::move(seq));

    emit undoRedoChanged(canUndo(), undoActionName(), canRedo(), redoActionName());
}

void HistoryManager::record(ActionSequence *actions) {
    Q_D(HistoryManager);
    std::unique_ptr<ActionSequence> entry(actions);
    if (!entry || entry->count() <= 0)
        return;

    entry->setHistoryId(d->m_nextHistoryId++);
    d->m_undoStack.push_back(std::move(entry));
    for (const auto &sequence : d->m_redoStack) {
        if (sequence.get() == d->m_savePoint) {
            d->m_savePoint = nullptr;
            d->m_isSavePointSet = false;
            break;
        }
    }
    d->m_redoStack.clear();
    emit undoRedoChanged(canUndo(), undoActionName(), canRedo(), redoActionName());
}

void HistoryManager::reset(const ResetState state) {
    Q_D(HistoryManager);
    qDebug() << "HistoryManager::reset()";
    d->m_savePoint = nullptr;
    d->m_isSavePointSet = state == ResetState::Saved;
    d->m_unsavedBaseline = state == ResetState::Unsaved;
    d->m_undoStack.clear();
    d->m_redoStack.clear();
    emit undoRedoChanged(canUndo(), "", canRedo(), "");
}

bool HistoryManager::isOnSavePoint() const {
    Q_D(const HistoryManager);
    if (d->m_unsavedBaseline)
        return false;
    if (!canUndo() && !canRedo())
        return true;
    return d->m_isSavePointSet && nextUndoEntry() == d->m_savePoint;
}

void HistoryManager::setSavePoint() {
    Q_D(HistoryManager);
    d->m_unsavedBaseline = false;
    d->m_isSavePointSet = true;
    d->m_savePoint = canUndo() ? d->m_undoStack.back().get() : nullptr;
    emit savePointChanged();
}

bool HistoryManager::canUndo() const {
    Q_D(const HistoryManager);
    return !d->m_undoStack.empty();
}

bool HistoryManager::canRedo() const {
    Q_D(const HistoryManager);
    return !d->m_redoStack.empty();
}

QString HistoryManager::undoActionName() const {
    const auto *entry = nextUndoEntry();
    return entry ? entry->name() : QString{};
}

QString HistoryManager::redoActionName() const {
    const auto *entry = nextRedoEntry();
    return entry ? entry->name() : QString{};
}

const ActionSequence *HistoryManager::nextUndoEntry() const {
    Q_D(const HistoryManager);
    return canUndo() ? d->m_undoStack.back().get() : nullptr;
}

const ActionSequence *HistoryManager::nextRedoEntry() const {
    Q_D(const HistoryManager);
    return canRedo() ? d->m_redoStack.back().get() : nullptr;
}
