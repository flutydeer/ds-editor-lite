#include "BottomPanelView.h"

#include "Controller/EditorViewController.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/Common/TabPanelTitleBar.h"
#include <QQuickItem>
#include "UI/Views/MixConsole/MixConsoleView.h"

BottomPanelView::BottomPanelView(QWidget *parent) : TabPanelView(AppGlobal::ClipEditor, parent) {
    m_clipEditorView = new ClipEditorView(this);
    registerPage(m_clipEditorView);
    registerPage(new MixConsoleView(this, MixConsoleView::Presentation::Quick));

    setPanelType(currentPagePanelType());
    auto *header = titleBar()->quickContent();
    editorViewController->registerInteractionArea(
        header, panelType(), EditorInteraction::defaultTargetForPanel(panelType()));
    connect(this, &TabPanelView::currentPageChanged, this,
            [this, header](const QString &, const AppGlobal::PanelType panelType) {
                setPanelType(panelType);
                editorViewController->updateInteractionArea(
                    header, panelType, EditorInteraction::defaultTargetForPanel(panelType));
                editorViewController->setActivePanel(panelType);
            });
    editorViewController->registerPanel(this);
}

BottomPanelView::~BottomPanelView() {
    editorViewController->unregisterInteractionArea(titleBar()->quickContent());
    editorViewController->unregisterPanel(this);
}

ClipEditorView *BottomPanelView::clipEditorView() const {
    return m_clipEditorView;
}
