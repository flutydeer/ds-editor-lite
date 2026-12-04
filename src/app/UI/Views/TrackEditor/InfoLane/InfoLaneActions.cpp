#include "InfoLaneActions.h"
#include "TempoLaneView.h"
#include "TimeSignatureLaneView.h"

#include "Controller/AppController.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"
#include "UI/Dialogs/Timeline/EditTimeSignatureDialog.h"
#include "UI/Utils/QuickMenu.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include "UI/Views/Common/EditorInputSurface.h"
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>

#include <QAction>
#include <QCoreApplication>
#include <QWindow>

namespace {
    void editTempo(InfoLaneItem &lane, int tick) {
        EditTempoDialog dialog(tick, appModel->timeline().tempoAt(tick),
                               EditorInputSurface(&lane).renderWindow());
        dialog.setProjectModal();
        if (dialog.exec() == QDialog::Accepted)
            appController->onSetTempoAt(tick, dialog.tempo());
    }

    void editTimeSignature(InfoLaneItem &lane, int barIndex) {
        const auto signature = appModel->timeline().timeSignatureAt(barIndex);
        EditTimeSignatureDialog dialog(barIndex, signature.numerator, signature.denominator,
                                       EditorInputSurface(&lane).renderWindow());
        dialog.setProjectModal();
        if (dialog.exec() == QDialog::Accepted)
            appController->onSetTimeSignatureAt(barIndex, dialog.numerator(), dialog.denominator());
    }

    void openMarkerMenu(InfoLaneItem &lane, bool tempo, int location, const QPoint &global) {
        auto menu = std::make_unique<QuickMenu>();
        const auto editLabel = tempo ? QCoreApplication::translate("TempoLaneView", "Edit Tempo...")
                                    : QCoreApplication::translate("TimeSignatureLaneView",
                                                                  "Edit Time Signature...");
        const auto removeLabel = tempo ? QCoreApplication::translate("TempoLaneView", "Remove Tempo")
                                      : QCoreApplication::translate("TimeSignatureLaneView",
                                                                    "Remove Time Signature");
        auto *edit = menu->addAction(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/edit_16_regular.svg")), editLabel);
        QObject::connect(edit, &QAction::triggered, &lane, [&lane, tempo, location] {
            if (tempo)
                editTempo(lane, location);
            else
                editTimeSignature(lane, location);
        });
        auto *remove = menu->addAction(
            IconUtils::menuIcon(QStringLiteral(":/svg/icons/delete_16_regular.svg")), removeLabel);
        remove->setEnabled(location != 0);
        QObject::connect(remove, &QAction::triggered, &lane, [tempo, location] {
            if (tempo)
                appController->onRemoveTempoAt(location);
            else
                appController->onRemoveTimeSignatureAt(location);
        });
        EditorContextMenuPresenter::popup(std::move(menu), &lane, global);
    }
}

void bindInfoLaneActions(InfoLaneItem &lane, InfoLaneItem::Kind kind) {
    if (kind != InfoLaneItem::Kind::Tempo && kind != InfoLaneItem::Kind::TimeSignature)
        return;
    const bool tempo = kind == InfoLaneItem::Kind::Tempo;
    QObject::connect(&lane, &InfoLaneItem::editRequested, &lane, [&lane, tempo](int location) {
        if (tempo)
            editTempo(lane, location);
        else
            editTimeSignature(lane, location);
    });
    QObject::connect(&lane, &InfoLaneItem::markerMenuRequested, &lane,
                     [&lane, tempo](int location, const QPoint &global) {
                         openMarkerMenu(lane, tempo, location, global);
                     });
}

TempoLaneView::TempoLaneView(QWidget *parent, bool detachable)
    : InfoLaneView(InfoLaneItem::Kind::Tempo, parent, detachable) {
    setObjectName(QStringLiteral("tempoLaneView"));
    bindInfoLaneActions(*m_item, InfoLaneItem::Kind::Tempo);
}

TimeSignatureLaneView::TimeSignatureLaneView(QWidget *parent, bool detachable)
    : InfoLaneView(InfoLaneItem::Kind::TimeSignature, parent, detachable) {
    setObjectName(QStringLiteral("timeSignatureLaneView"));
    bindInfoLaneActions(*m_item, InfoLaneItem::Kind::TimeSignature);
}
