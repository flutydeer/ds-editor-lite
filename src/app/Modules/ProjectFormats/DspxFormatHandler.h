#ifndef DS_EDITOR_LITE_DSPXFORMATHANDLER_H
#define DS_EDITOR_LITE_DSPXFORMATHANDLER_H

#include "IProjectFormatHandler.h"

class DspxFormatHandler final : public IProjectFormatHandler {
public:
    ProjectFormatDescriptor descriptor() const override;
    bool probe(const QByteArray &header) const override;
    IProjectLoadSession *createSession(const ProjectLoadRequest &request, IDocumentWorkflowUi *ui,
                                       QObject *parent) override;
    ProjectImportConfigPage *createConfigPage(QObject *parent) override;
};

#endif // DS_EDITOR_LITE_DSPXFORMATHANDLER_H
