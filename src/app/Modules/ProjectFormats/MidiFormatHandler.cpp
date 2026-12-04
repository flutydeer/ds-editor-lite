#include "MidiFormatHandler.h"

#include "Controller/DocumentWorkflow/MidiLoadSession.h"
#include "Modules/ProjectConverters/MidiConfigPage.h"

ProjectFormatDescriptor MidiFormatHandler::descriptor() const {
    ProjectFormatDescriptor result;
    result.id = QStringLiteral("midi");
    result.displayName = QStringLiteral("MIDI");
    result.extensions = {QStringLiteral("mid"), QStringLiteral("midi")};
    result.canOpen = true;
    result.canImport = true;
    result.canExport = true;
    return result;
}

bool MidiFormatHandler::probe(const QByteArray &header) const {
    return header.size() >= 4 && header.startsWith("MThd");
}

IProjectLoadSession *MidiFormatHandler::createSession(const ProjectLoadRequest &request,
                                                      IDocumentWorkflowUi * /*ui*/,
                                                      QObject *parent) {
    return new MidiLoadSession(this, request.filePath, request.purpose, request.requestId,
                               request.interactive, request.encoding, request.importTempo,
                               request.importTimeSignature, parent);
}

ProjectImportConfigPage *MidiFormatHandler::createConfigPage(QObject *parent) {
    return new MidiConfigPage({}, parent);
}
