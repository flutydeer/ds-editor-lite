#include "DocumentChanges.h"

namespace Automation {
    namespace {
        QString fieldPath(const RevisionPart part) {
            switch (part) {
                case RevisionPart::DocumentEdits:
                    return QStringLiteral("document");
                case RevisionPart::Name:
                    return QStringLiteral("name");
                case RevisionPart::Gain:
                    return QStringLiteral("gain");
                case RevisionPart::Pan:
                    return QStringLiteral("pan");
                case RevisionPart::Mute:
                    return QStringLiteral("mute");
                case RevisionPart::Solo:
                    return QStringLiteral("solo");
                case RevisionPart::Color:
                    return QStringLiteral("color_index");
                case RevisionPart::Geometry:
                    return QStringLiteral("geometry");
                case RevisionPart::Notes:
                    return QStringLiteral("notes");
                case RevisionPart::WordPrediction:
                    return QStringLiteral("prediction");
                case RevisionPart::ParameterPrediction:
                    return QStringLiteral("parameters.original");
                case RevisionPart::EditedParameter:
                    return QStringLiteral("parameters.edited");
                case RevisionPart::Loop:
                    return QStringLiteral("loop");
            }
            Q_UNREACHABLE_RETURN({});
        }
    }

    void DocumentChanges::record(const Revision revision, const RevisionScope &written) {
        if (written.isEmpty()) {
            // Structural edits and history navigation also retire deleted object keys.
            m_barrier = revision;
            m_lastChanged.clear();
            return;
        }
        for (const auto &field : written) {
            m_lastChanged.insert(field, revision);
            if (field.part != RevisionPart::WordPrediction &&
                field.part != RevisionPart::ParameterPrediction)
                m_lastChanged.insert(RevisionField::documentEdits(), revision);
        }
    }

    std::optional<AutomationError>
        DocumentChanges::conflict(const DocumentVersion &current, const Revision base,
                                  const RevisionScope &dependencies) const {
        if (base == current.revision)
            return {};
        if (base > current.revision || dependencies.isEmpty())
            return AutomationError::revisionConflict(current.documentId, base, current.revision);
        if (base < m_barrier) {
            auto error =
                AutomationError::revisionConflict(current.documentId, base, current.revision);
            error.reason = QStringLiteral("document_barrier");
            error.changedAt = m_barrier;
            return error;
        }
        for (const auto &field : dependencies) {
            const auto changed = m_lastChanged.value(field);
            if (changed <= base)
                continue;
            auto error =
                AutomationError::revisionConflict(current.documentId, base, current.revision);
            error.reason = QStringLiteral("target_changed");
            error.changedAt = changed;
            error.fieldPath = fieldPath(field.part);
            if (field.object.kind != ObjectKind::Unknown)
                error.object = field.object;
            return error;
        }
        return {};
    }

} // namespace Automation
