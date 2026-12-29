#ifndef HISTORYMANAGERPRIVATE_H
#define HISTORYMANAGERPRIVATE_H

#include <memory>
#include <vector>

class ActionSequence;
class HistoryManager;

class HistoryManagerPrivate {
    Q_DECLARE_PUBLIC(HistoryManager);

public:
    std::vector<std::unique_ptr<ActionSequence>> m_undoStack;
    std::vector<std::unique_ptr<ActionSequence>> m_redoStack;
    ActionSequence *m_savePoint = nullptr;
    bool m_isSavePointSet = false;
    bool m_unsavedBaseline = false;
    quint64 m_nextHistoryId = 1;

private:
    HistoryManager *q_ptr = nullptr;
};



#endif // HISTORYMANAGERPRIVATE_H
