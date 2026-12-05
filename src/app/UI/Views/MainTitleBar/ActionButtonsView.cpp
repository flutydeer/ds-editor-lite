#include "ActionButtonsView.h"

#include <lite/History/HistoryManager.h>
#include "Controller/UndoRedoController.h"
#include "TitleBarItem.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>

#include <QQuickItem>

ActionButtonsView::ActionButtonsView(QObject *parent) : QObject(parent) {
    installEditorQuickIcons(sharedEditorQmlEngine());
    m_undoActionName = historyManager->undoActionName();
    m_redoActionName = historyManager->redoActionName();
    auto properties = colors();
    properties.insert(labels());
    properties.insert("canUndo", historyManager->canUndo());
    properties.insert("canRedo", historyManager->canRedo());
    m_item = createTitleBarItem(QUrl(QStringLiteral("qrc:/ui/DocumentActions.qml")), *this,
                                   properties);
    m_hint = new ToolTipFilter(m_item);
    connect(m_item, SIGNAL(saveRequested()), this, SIGNAL(saveTriggered()));
    connect(m_item, SIGNAL(undoRequested()), this, SIGNAL(undoTriggered()));
    connect(m_item, SIGNAL(redoRequested()), this, SIGNAL(redoTriggered()));
    connect(m_item, SIGNAL(hintRequested(QString)), this, SLOT(showHint(QString)));
    connect(m_item, &QQuickItem::visibleChanged, this, [this] {
        if (!m_item->isVisible())
            m_hint->setHovered(false);
    });
    connect(this, &ActionButtonsView::undoTriggered, undoRedoController,
            &UndoRedoController::requestUndo);
    connect(this, &ActionButtonsView::redoTriggered, undoRedoController,
            &UndoRedoController::requestRedo);
    connect(historyManager, &HistoryManager::undoRedoChanged, this,
            &ActionButtonsView::onUndoRedoChanged);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this] { updateProperties(colors()); });
}

QVariantMap ActionButtonsView::colors() const {
    const auto palette = IconUtils::defaultActionPalette();
    const auto *theme = ThemeManager::instance();
    return {
        {"iconColor",         palette.normal                                       },
        {"disabledIconColor", palette.disabled                                     },
        {"hoverColor",        theme->semanticColor(QStringLiteral("accent.subtle"))},
        {"pressedColor",      theme->semanticColor(QStringLiteral("accent.muted")) }
    };
}

QVariantMap ActionButtonsView::labels() const {
    const auto actionLabel = [](const QString &verb, const QString &name) {
        return name.isEmpty() ? verb : verb + QLatin1Char(' ') + name;
    };
    return {
        {"saveLabel", tr("Save Project")},
        {"undoLabel", actionLabel(tr("Undo"), m_undoActionName)},
        {"redoLabel", actionLabel(tr("Redo"), m_redoActionName)}
    };
}

void ActionButtonsView::updateProperties(const QVariantMap &properties) {
    if (auto *strip = rootObject()) {
        for (auto it = properties.cbegin(); it != properties.cend(); ++it)
            strip->setProperty(it.key().toLatin1().constData(), it.value());
    }
}

void ActionButtonsView::onUndoRedoChanged(bool canUndo, const QString &undoActionName, bool canRedo,
                                          const QString &redoActionName) {
    m_undoActionName = undoActionName;
    m_redoActionName = redoActionName;
    auto properties = labels();
    properties.insert("canUndo", canUndo);
    properties.insert("canRedo", canRedo);
    updateProperties(properties);
}

void ActionButtonsView::retranslate() {
    m_undoActionName = historyManager->undoActionName();
    m_redoActionName = historyManager->redoActionName();
    updateProperties(labels());
}

void ActionButtonsView::showHint(const QString &text) {
    m_hint->setHovered(false);
    if (!text.isEmpty()) {
        m_hint->setTitle(text);
        m_hint->setHovered(true, m_item);
    }
}
