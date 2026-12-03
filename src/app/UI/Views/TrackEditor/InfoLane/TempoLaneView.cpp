#include "TempoLaneView.h"

#include "Controller/AppController.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include <lite/ProjectModel/AppModel/AppModel.h>

#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Utils/IconUtils.h>

TempoLaneView::TempoLaneView(QWidget *parent, bool detachable)
    : InfoLaneView(InfoLaneItem::Kind::Tempo, parent, detachable) {
    setObjectName(QStringLiteral("tempoLaneView"));
    connect(m_item, &InfoLaneItem::editRequested, this, &TempoLaneView::openEditorFor);
    connect(m_item, &InfoLaneItem::markerMenuRequested, this, &TempoLaneView::openMarkerMenu);
}

void TempoLaneView::openMarkerMenu(int tick, const QPoint &globalPos) {
    auto menu = std::make_unique<Menu>(this);

    auto *editAction =
        menu->addAction(tr("Edit Tempo..."), this, [this, tick] { openEditorFor(tick); });
    editAction->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/edit_16_regular.svg")));

    const auto removeAction =
        menu->addAction(tr("Remove Tempo"), this, [tick] { appController->onRemoveTempoAt(tick); });
    removeAction->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")));
    removeAction->setEnabled(tick != 0);

    EditorContextMenuPresenter::popup(std::move(menu), m_item, globalPos);
}

void TempoLaneView::openEditorFor(const int tick) {
    EditTempoDialog dialog(tick, appModel->timeline().tempoAt(tick), window());
    dialog.setProjectModal();
    if (dialog.exec() != QDialog::Accepted)
        return;
    appController->onSetTempoAt(tick, dialog.tempo());
}
