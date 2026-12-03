#include "TimeSignatureLaneView.h"

#include "Controller/AppController.h"
#include "UI/Dialogs/Timeline/EditTimeSignatureDialog.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include <lite/ProjectModel/AppModel/AppModel.h>

#include <lite/GUI/Controls/Menu.h>
#include <lite/GUI/Utils/IconUtils.h>

TimeSignatureLaneView::TimeSignatureLaneView(QWidget *parent, bool detachable)
    : InfoLaneView(InfoLaneItem::Kind::TimeSignature, parent, detachable) {
    setObjectName(QStringLiteral("timeSignatureLaneView"));
    connect(m_item, &InfoLaneItem::editRequested, this, &TimeSignatureLaneView::openEditorFor);
    connect(m_item, &InfoLaneItem::markerMenuRequested, this,
            &TimeSignatureLaneView::openMarkerMenu);
}

void TimeSignatureLaneView::openMarkerMenu(int barIndex, const QPoint &globalPos) {
    auto menu = std::make_unique<Menu>(this);

    auto *editAction = menu->addAction(tr("Edit Time Signature..."), this,
                                      [this, barIndex] { openEditorFor(barIndex); });
    editAction->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/edit_16_regular.svg")));

    const auto removeAction = menu->addAction(tr("Remove Time Signature"), this, [barIndex] {
        appController->onRemoveTimeSignatureAt(barIndex);
    });
    removeAction->setIcon(IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")));
    // The bar 0 anchor point can be edited but never removed
    removeAction->setEnabled(barIndex != 0);

    EditorContextMenuPresenter::popup(std::move(menu), m_item, globalPos);
}

void TimeSignatureLaneView::openEditorFor(const int barIndex) {
    // Prefill with the signature governing this bar; confirming inserts a new
    // point when none exists exactly at the bar yet, or edits the existing one
    const auto signature = appModel->timeline().timeSignatureAt(barIndex);
    EditTimeSignatureDialog dialog(barIndex, signature.numerator, signature.denominator, window());
    dialog.setProjectModal();
    if (dialog.exec() != QDialog::Accepted)
        return;
    appController->onSetTimeSignatureAt(barIndex, dialog.numerator(), dialog.denominator());
}
