#include "InfoLaneActions.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/AppController.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"
#include "UI/Dialogs/Timeline/EditTimeSignatureDialog.h"
#include "UI/Utils/QuickMenu.h"
#include "UI/Views/Common/EditorContextMenuPresenter.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/Support/ObjectContext.h>

#include <QAction>
#include <QCoreApplication>
#include <QPointer>
#include <QWindow>
#include <algorithm>
#include <functional>
#include <optional>
#include <utility>

namespace {
    template <class Marker>
    std::optional<Marker> markerAt(const QList<Marker> &points, int location, int Marker::*position) {
        const auto point = std::ranges::lower_bound(points, location, {}, position);
        if (point == points.end() || (*point).*position != location)
            return std::nullopt;
        return *point;
    }

    void showMarkerEditor(InfoLaneItem &lane, TimelineMarkerDialog &dialog,
                          std::function<void()> commit) {
        const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
        const auto documentId = runtime ? runtime->documentVersion().documentId
                                        : Automation::DocumentId{};
        dialog.setProjectModal();
        QObject::connect(&lane, &QObject::destroyed, &dialog, &QObject::deleteLater);
        QObject::connect(&lane, &QQuickItem::windowChanged, &dialog, &QuickFormDialog::reject);
        QObject::connect(&dialog, &QuickFormDialog::finished, &dialog, &QObject::deleteLater);
        ObjectContext::connect(&dialog, &QuickFormDialog::accepted, &lane,
                               [runtime, documentId, commit = std::move(commit)] {
                                   if (runtime && runtime->documentVersion().documentId == documentId)
                                       commit();
                               });
        dialog.show();
        dialog.requestActivate();
    }

    void editTempo(InfoLaneItem &lane, int tick) {
        const auto &timeline = appModel->timeline();
        const auto marker = markerAt(timeline.tempos(), tick, &Tempo::pos);
        auto *dialog = new EditTempoDialog(tick, timeline.tempoAt(tick), quickItemWindow(&lane));
        showMarkerEditor(lane, *dialog, [dialog, tick, marker] {
            if (markerAt(appModel->timeline().tempos(), tick, &Tempo::pos) == marker)
                appController->onSetTempoAt(tick, dialog->tempo());
        });
    }

    void editTimeSignature(InfoLaneItem &lane, int barIndex) {
        const auto &timeline = appModel->timeline();
        const auto marker = markerAt(timeline.timeSignatures(), barIndex, &TimeSignature::barIndex);
        const auto signature = timeline.timeSignatureAt(barIndex);
        auto *dialog = new EditTimeSignatureDialog(barIndex, signature.numerator,
                                                   signature.denominator, quickItemWindow(&lane));
        showMarkerEditor(lane, *dialog, [dialog, barIndex, marker] {
            const auto &points = appModel->timeline().timeSignatures();
            if (markerAt(points, barIndex, &TimeSignature::barIndex) == marker)
                appController->onSetTimeSignatureAt(barIndex, dialog->numerator(), dialog->denominator());
        });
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
