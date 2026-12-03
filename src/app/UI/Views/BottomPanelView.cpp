#include "BottomPanelView.h"

#include "Controller/EditorViewController.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include <QQuickItem>
#include "UI/Views/MixConsole/MixConsoleView.h"

BottomPanelView::BottomPanelView(QWidget *parent) : TabPanelView(AppGlobal::ClipEditor, parent) {
    m_clipEditorView = new ClipEditorView;
    registerPage(m_clipEditorView);
    registerPage(new MixConsoleView);

    setPanelType(currentPagePanelType());
    editorViewController->registerInteractionArea(
        titleBar(), panelType(), EditorInteraction::defaultTargetForPanel(panelType()));
    auto *header = titleBar()->tabBar()->quickContent();
    editorViewController->registerInteractionArea(
        header, panelType(), EditorInteraction::defaultTargetForPanel(panelType()));
    connect(this, &TabPanelView::currentPageChanged, this,
            [this, header](const QString &, const AppGlobal::PanelType panelType) {
                setPanelType(panelType);
                editorViewController->updateInteractionArea(
                    titleBar(), panelType, EditorInteraction::defaultTargetForPanel(panelType));
                editorViewController->updateInteractionArea(
                    header, panelType, EditorInteraction::defaultTargetForPanel(panelType));
                editorViewController->setActivePanel(panelType);
            });
    editorViewController->registerPanel(this);
}

BottomPanelView::~BottomPanelView() {
    editorViewController->unregisterInteractionArea(titleBar()->tabBar()->quickContent());
    editorViewController->unregisterInteractionArea(titleBar());
    editorViewController->unregisterPanel(this);
}

ClipEditorView *BottomPanelView::clipEditorView() const {
    return m_clipEditorView;
}
