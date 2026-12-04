#ifndef DS_EDITOR_LITE_PROJECTIMPORTCONFIGDIALOG_H
#define DS_EDITOR_LITE_PROJECTIMPORTCONFIGDIALOG_H

#include "UI/Dialogs/Base/Dialog.h"

class ProjectImportConfigPage;
class QQuickWidget;

class ProjectImportConfigDialog : public Dialog {
    Q_OBJECT
public:
    explicit ProjectImportConfigDialog(WindowDialogs::Owner parent = nullptr);
    ~ProjectImportConfigDialog() override;

    void setPage(ProjectImportConfigPage *page);
    [[nodiscard]] ProjectImportConfigPage *page() const;

protected:
    enum class Variant { Project, MidiConverter, BatchMidi };
    ProjectImportConfigDialog(Variant variant, WindowDialogs::Owner parent);

private:
    const Variant m_variant;
    QQuickWidget *m_view = nullptr;
    ProjectImportConfigPage *m_page = nullptr;
};

#endif // DS_EDITOR_LITE_PROJECTIMPORTCONFIGDIALOG_H
