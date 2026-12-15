#include "SingerChangeDialog.h"
#include "Utils/LanguageDisplayUtils.h"

SingerChangeDialog::SingerChangeDialog(const LanguageCompatibility::RepairImpact &impact,
                                       Target target, const SingerInfo &singer,
                                       WindowDialogs::Owner owner)
    : MessageDialog(tr("Change Singer"), {}, owner) {
    const bool clip = target == Target::Clip;
    QStringList lines;
    if (impact.conflictedNotes > 0) {
        QStringList languages;
        for (const auto &id : impact.conflictLanguages)
            languages.append(LanguageDisplayUtils::displayName(id));
        lines.append(tr("%L1 note(s) declare %2, which the new singer cannot convert.")
                         .arg(impact.conflictedNotes)
                         .arg(languages.join(tr(", "))));
    }
    if (impact.clearedPronunciations > 0) {
        const auto warning = clip
            ? tr("Keeping languages clears the edited pronunciation of %L1 note(s).")
            : tr("Switching clears the edited pronunciation of %L1 note(s).");
        lines.append(warning.arg(impact.clearedPronunciations));
    }

    setProjectModal();
    addButton(tr("Cancel"), Cancel, QPlatformDialogHelper::RejectRole);
    if (clip)
        addButton(tr("Keep Languages"), Keep, QPlatformDialogHelper::AcceptRole);
    else
        addAccentButton(tr("Continue"), Keep, QPlatformDialogHelper::AcceptRole);
    const auto fallback = clip ? LanguageCompatibility::fallbackLanguage(singer) : QString{};
    if (!fallback.isEmpty()) {
        const auto language = LanguageDisplayUtils::displayName(fallback);
        if (impact.clearedPronunciationsWithRepair > 0) {
            lines.append(tr("Repairing clears the edited pronunciation of %L1 note(s).")
                             .arg(impact.clearedPronunciationsWithRepair));
        }
        lines.append(tr("Repairing redeclares the affected notes as %1 so they can be sung again.")
                         .arg(language));
        addAccentButton(tr("Repair to %1").arg(language), Repair, QPlatformDialogHelper::AcceptRole);
    }
    setMessage(lines.join(u'\n'));
    connect(this, &QuickDialogWindow::closed, this, &QObject::deleteLater);
}
