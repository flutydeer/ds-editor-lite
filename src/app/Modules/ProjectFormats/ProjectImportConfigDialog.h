#ifndef DS_EDITOR_LITE_PROJECTIMPORTCONFIGDIALOG_H
#define DS_EDITOR_LITE_PROJECTIMPORTCONFIGDIALOG_H

#include "UI/Dialogs/Base/QuickFormDialog.h"

class ProjectImportConfigPage;

class ProjectImportConfigDialog : public QuickFormDialog {
    Q_OBJECT
public:
    explicit ProjectImportConfigDialog(WindowDialogs::Owner parent = nullptr);
    ~ProjectImportConfigDialog() override;

    void setPage(ProjectImportConfigPage *page, const QSize &requestedSize = {});
    [[nodiscard]] ProjectImportConfigPage *page() const;

protected:
    enum class Variant { Project, BatchMidi };
    ProjectImportConfigDialog(Variant variant, WindowDialogs::Owner parent);

private:
    void syncImportCommands();
    void syncWindowHeight();

    const Variant m_variant;
    ProjectImportConfigPage *m_page = nullptr;
    bool m_singleFileImport = false;
};

#endif // DS_EDITOR_LITE_PROJECTIMPORTCONFIGDIALOG_H
