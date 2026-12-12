#include "ActionButtonsView.h"

#include <lite/History/HistoryManager.h>
#include "Controller/UndoRedoController.h"
#include "TitleBarItem.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Controls/ToolTipFilter.h>

namespace {
    QString actionLabel(const QString &verb, const QString &name) {
        return name.isEmpty() ? verb : verb + QLatin1Char(' ') + name;
    }
}

ActionButtonsView::ActionButtonsView(QObject *parent)
    : QObject(parent), m_history(historyManager), m_hint(new ToolTipFilter(this)) {
    installEditorQuickIcons(sharedEditorQmlEngine());
    m_item = createTitleBarItem(QUrl(QStringLiteral("qrc:/ui/DocumentActions.qml")), *this,
                                {{"controller", QVariant::fromValue(this)}});
    connect(m_item, &QQuickItem::visibleChanged, this, [this] {
        if (!m_item->isVisible())
            m_hint->setHovered(false);
    });
    connect(this, &ActionButtonsView::undoTriggered, undoRedoController,
            &UndoRedoController::requestUndo);
    connect(this, &ActionButtonsView::redoTriggered, undoRedoController,
            &UndoRedoController::requestRedo);
    connect(m_history, &HistoryManager::undoRedoChanged, this, &ActionButtonsView::historyChanged);
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this,
            &ActionButtonsView::historyChanged);
}

ActionButtonsView::~ActionButtonsView() {
    delete m_item;
}

bool ActionButtonsView::canUndo() const { return m_history->canUndo(); }
bool ActionButtonsView::canRedo() const { return m_history->canRedo(); }

QString ActionButtonsView::undoLabel() const {
    return actionLabel(tr("Undo"), m_history->undoActionName());
}

QString ActionButtonsView::redoLabel() const {
    return actionLabel(tr("Redo"), m_history->redoActionName());
}

void ActionButtonsView::showHint(const QString &text, QQuickItem *source) {
    m_hint->updateHint(text, source);
}
