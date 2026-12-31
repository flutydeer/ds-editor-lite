#ifndef DOCUMENTCHANGES_H
#define DOCUMENTCHANGES_H

#include "AutomationTypes.h"

#include <QHash>

namespace Automation {

    enum class RevisionPart {
        DocumentEdits,
        Name,
        Gain,
        Pan,
        Mute,
        Solo,
        Color,
        Geometry,
        Notes,
        WordPrediction,
        ParameterPrediction,
        EditedParameter,
        Loop,
    };

    struct RevisionField {
        ObjectRef object;
        RevisionPart part;
        int parameter = -1;

        static RevisionField documentEdits() {
            return {{}, RevisionPart::DocumentEdits};
        }

        static RevisionField track(TrackId id, RevisionPart part) {
            return {
                {ObjectKind::Track, id.value()},
                part
            };
        }

        static RevisionField clip(ClipId id, RevisionPart part, int parameter = -1) {
            return {
                {ObjectKind::Clip, id.value()},
                part, parameter
            };
        }

        static RevisionField master(RevisionPart part) {
            return {{}, part};
        }

        friend bool operator==(const RevisionField &, const RevisionField &) = default;

        friend size_t qHash(const RevisionField &field, size_t seed = 0) noexcept {
            return qHashMulti(seed, field.object.kind, field.object.value, field.part,
                              field.parameter);
        }
    };

    // Empty scopes are conservative: require the current revision on read and
    // invalidate all older bases on write.
    using RevisionScope = QList<RevisionField>;

    class DocumentChanges final {
    public:
        void record(Revision revision, const RevisionScope &written);
        [[nodiscard]] std::optional<AutomationError>
            conflict(const DocumentVersion &current, Revision base,
                     const RevisionScope &dependencies) const;

    private:
        Revision m_barrier = 0;
        QHash<RevisionField, Revision> m_lastChanged;
    };

} // namespace Automation

#endif // DOCUMENTCHANGES_H
