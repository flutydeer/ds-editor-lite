#ifndef IDOCUMENTWORKFLOWUI_H
#define IDOCUMENTWORKFLOWUI_H

#include "ProjectLoadTypes.h"

#include <QString>
#include <lite/GUI/Utils/WindowOwner.h>

enum class SaveDecision { Save, Discard, Cancel };
enum class FileConflictDecision { SaveAs, Overwrite, Cancel };

class IDocumentWorkflowUi {
public:
    virtual ~IDocumentWorkflowUi() = default;

    [[nodiscard]] virtual WindowDialogs::Owner documentWorkflowOwner() = 0;
    [[nodiscard]] virtual SaveDecision askDocumentSaveDecision() = 0;

    [[nodiscard]] virtual FileConflictDecision askDocumentFileConflict(const QString &) {
        return FileConflictDecision::Cancel;
    }
    [[nodiscard]] virtual QString chooseDocumentSavePath(const QString &suggestedPath) = 0;
    [[nodiscard]] virtual bool confirmOpenWithoutPackageMetadata() = 0;
    virtual void showDocumentWorkflowError(const ProjectOperationError &error) = 0;
    virtual void showDocumentWorkflowBusy() = 0;
};

#endif // IDOCUMENTWORKFLOWUI_H
