#include "ProjectAutomationFacade.h"
#include "OperationIds.h"

#include "Controller/Actions/AppModel/Clip/ClipActions.h"
#include "Controller/Actions/AppModel/Clip/MoveClipsWithNewTrackActions.h"
#include "Controller/Actions/AppModel/Import/BatchImportActions.h"
#include "Controller/Actions/AppModel/Track/TrackActions.h"
#include "Global/AppGlobal.h"
#include "UI/Views/TrackEditor/AudioClipDragState.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/AutomationWire/PublicConstants.h>
#include <lite/ProjectModel/Utils/DiffscopeAudioWorkspace.h>
#include <lite/ProjectModel/Utils/ClipResizeUtils.h>

#include <QDataStream>
#include <QFileInfo>
#include <QIODevice>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <limits>
#include <vector>

namespace Automation {
    namespace {
        constexpr auto kAudioFormatDataKey = "diffscope.audio.formatData";

        QByteArray trackInsertFingerprint(const qsizetype index,
                                          const QList<TrackDraftDto> &tracks) {
            QByteArray result;
            QDataStream stream(&result, QIODevice::WriteOnly);
            stream << index << tracks.size();
            for (const auto &track : tracks)
                stream << fingerprint(track);
            return result;
        }

        QByteArray clipDuplicateFingerprint(const QList<ClipId> &ids,
                                            const ClipDuplicateDestinationDto &destination) {
            QByteArray result;
            QDataStream stream(&result, QIODevice::WriteOnly);
            for (const auto id : ids)
                stream << id.value();
            stream << destination.targetTrackId.has_value()
                   << destination.targetTrackId.value_or(TrackId()).value()
                   << destination.targetStart;
            return result;
        }

        bool audioInfoEqual(const AudioInfoModel &left, const AudioInfoModel &right) {
            return left.chunkSize == right.chunkSize && left.mipmapScale == right.mipmapScale &&
                   left.sampleRate == right.sampleRate && left.channels == right.channels &&
                   left.frames == right.frames && left.peakCache == right.peakCache &&
                   left.peakCacheMipmap == right.peakCacheMipmap &&
                   left.peakCacheChannels == right.peakCacheChannels &&
                   left.peakCacheMipmapChannels == right.peakCacheMipmapChannels;
        }

        bool decodeSourceMatches(const AudioClip &clip, const AudioAssetSnapshotDto &asset) {
            return clip.sourceGeneration() == asset.sourceGeneration && clip.path() == asset.path &&
                   clip.workspace().value(kAudioFormatDataKey) == asset.formatData;
        }

        bool resolveSourceMatches(const AudioClip &clip, const AudioAssetSnapshotDto &asset) {
            const auto pathInfo = clip.pathInfo();
            return clip.sourceGeneration() == asset.sourceGeneration && clip.path() == asset.path &&
                   pathInfo.relativeDir == asset.pathInfo.relativeDir &&
                   pathInfo.sha512 == asset.pathInfo.sha512;
        }

        MutationResult cacheMutationResult(DocumentSession &session, const bool changed,
                                           const bool validateOnly) {
            MutationResult result;
            result.previous = session.version();
            result.current = result.previous;
            result.changed = changed;
            result.validatedOnly = validateOnly;
            return result;
        }

        AutomationError staleAudioAsset(const ClipId clipId) {
            auto error = AutomationError::invalidArgument(
                QStringLiteral("expected_asset"), QStringLiteral("Audio clip source changed"));
            error.object = ObjectRef{ObjectKind::Clip, clipId.value()};
            return error;
        }

        AutomationError invalidResolvedAudioPath(const ClipId clipId, QString message) {
            auto error = AutomationError::invalidArgument(QStringLiteral("resolved_path"),
                                                          std::move(message));
            error.object = ObjectRef{ObjectKind::Clip, clipId.value()};
            return error;
        }

        bool validClipProperties(const ClipPropertiesDto &properties) {
            const auto localEnd = static_cast<qint64>(properties.clipStart) + properties.clipLen;
            const auto visibleStart = static_cast<qint64>(properties.start) + properties.clipStart;
            const auto visibleEnd = visibleStart + properties.clipLen;
            return localEnd <= std::numeric_limits<int>::max() && visibleStart >= 0 &&
                   visibleEnd <= std::numeric_limits<int>::max() && properties.length >= 0 &&
                   properties.clipStart >= 0 && properties.clipLen >= 0 &&
                   std::isfinite(properties.gain) && std::isfinite(properties.trimStartMs) &&
                   std::isfinite(properties.playLengthMs) &&
                   std::isfinite(properties.materialLengthMs);
        }

        // Check every requested field on admission, but record only changed values on commit.
        RevisionScope trackFields(const TrackPropertiesPatchDto &patch,
                                  const Track::TrackProperties *previous = nullptr) {
            RevisionScope fields;
            if (patch.name && (!previous || *patch.name != previous->name))
                fields.append(RevisionField::track(patch.id, RevisionPart::Name));
            if (patch.gain && (!previous || *patch.gain != previous->gain))
                fields.append(RevisionField::track(patch.id, RevisionPart::Gain));
            if (patch.pan && (!previous || *patch.pan != previous->pan))
                fields.append(RevisionField::track(patch.id, RevisionPart::Pan));
            if (patch.mute && (!previous || *patch.mute != previous->mute))
                fields.append(RevisionField::track(patch.id, RevisionPart::Mute));
            if (patch.solo && (!previous || *patch.solo != previous->solo))
                fields.append(RevisionField::track(patch.id, RevisionPart::Solo));
            return fields;
        }

        RevisionScope clipFields(const ClipPropertiesPatchDto &patch,
                                 const Clip::ClipCommonProperties *previous = nullptr) {
            if (patch.targetTrackId || patch.start || patch.length || patch.clipStart ||
                patch.clipLen)
                return {};
            RevisionScope fields;
            if (patch.name && (!previous || *patch.name != previous->name))
                fields.append(RevisionField::clip(patch.id, RevisionPart::Name));
            if (patch.gain && (!previous || *patch.gain != previous->gain))
                fields.append(RevisionField::clip(patch.id, RevisionPart::Gain));
            if (patch.mute && (!previous || *patch.mute != previous->mute))
                fields.append(RevisionField::clip(patch.id, RevisionPart::Mute));
            return fields;
        }

        bool clipGeometryEqual(const Clip::ClipCommonProperties &left,
                               const ClipPropertiesDto &right) {
            return left.start == right.start && left.length == right.length &&
                   left.clipStart == right.clipStart && left.clipLen == right.clipLen &&
                   left.trimStartMs == right.trimStartMs &&
                   left.playLengthMs == right.playLengthMs &&
                   left.materialLengthMs == right.materialLengthMs;
        }

        bool clipPropertiesEqual(const Clip::ClipCommonProperties &left,
                                 const ClipPropertiesDto &right) {
            return left.id == right.id.value() && left.name == right.name &&
                   left.gain == right.gain && left.mute == right.mute &&
                   clipGeometryEqual(left, right);
        }

        RevisionScope changedClipFields(const Clip::ClipCommonProperties &previous,
                                        const ClipPropertiesDto &next) {
            if (!clipGeometryEqual(previous, next))
                return {};
            return clipFields(
                {.id = next.id, .name = next.name, .gain = next.gain, .mute = next.mute},
                &previous);
        }

        Clip::ClipCommonProperties toModelProperties(const ClipPropertiesDto &properties) {
            Clip::ClipCommonProperties result;
            result.id = properties.id.value();
            result.name = properties.name;
            result.start = properties.start;
            result.length = properties.length;
            result.clipStart = properties.clipStart;
            result.clipLen = properties.clipLen;
            result.gain = properties.gain;
            result.mute = properties.mute;
            result.trimStartMs = properties.trimStartMs;
            result.playLengthMs = properties.playLengthMs;
            result.materialLengthMs = properties.materialLengthMs;
            return result;
        }

        ClipPropertiesDto toDto(const Clip::ClipCommonProperties &properties) {
            return {ClipId(properties.id),
                    properties.name,
                    properties.start,
                    properties.length,
                    properties.clipStart,
                    properties.clipLen,
                    properties.gain,
                    properties.mute,
                    properties.trimStartMs,
                    properties.playLengthMs,
                    properties.materialLengthMs};
        }

        AutomationError invalidModelError() {
            AutomationError error;
            error.code = AutomationErrorCode::InternalError;
            error.message = QStringLiteral("Document session has no AppModel");
            return error;
        }

        // A duplicate owns every part of its source: notes, parameters, voice and
        // audio asset. Only the identity-bearing values are refreshed, so a copy
        // never shares curve, node or keyframe ids with the clip it came from.
        ClipDraftDto duplicateClipDraft(const Clip &source, const ClipPropertiesDto &geometry,
                                        const QString &clientRef) {
            auto draft = clipDraftDto(source);
            draft.clientRef = clientRef;
            draft.properties.id = {};
            draft.properties.start = geometry.start;
            draft.properties.length = geometry.length;
            draft.properties.clipStart = geometry.clipStart;
            draft.properties.clipLen = geometry.clipLen;
            draft.properties.trimStartMs = geometry.trimStartMs;
            draft.properties.playLengthMs = geometry.playLengthMs;
            draft.properties.materialLengthMs = geometry.materialLengthMs;
            for (auto &keyframe : draft.ownSpeakerMixData.dynamicKeyframes)
                keyframe.id = IdGenerator::instance()->next();
            for (auto &parameter : draft.params) {
                for (auto &curve : parameter.curves) {
                    curve.id = {};
                    for (auto &node : curve.nodes)
                        node.id = {};
                }
            }
            return draft;
        }
    }

    ProjectAutomationFacade::ProjectAutomationFacade(AutomationDispatcher &dispatcher,
                                                     CommandCommitter &committer,
                                                     DocumentObjectResolver &objects)
        : m_dispatcher(dispatcher), m_committer(committer), m_objects(objects) {
    }

    AutomationResult<ProjectSnapshotDto>
        ProjectAutomationFacade::getProject(const DocumentId &documentId) {
        return m_dispatcher.dispatchDocumentQuery<ProjectSnapshotDto>(
            OperationIds::project::get, documentId, [](DocumentSession &session) {
                auto *model = session.model();
                if (!model)
                    return AutomationResult<ProjectSnapshotDto>(invalidModelError());
                ProjectSnapshotDto result;
                result.document = session.version();
                for (const auto *track : model->tracks()) {
                    TrackSnapshotDto trackSnapshot;
                    trackSnapshot.id = TrackId(track->id());
                    trackSnapshot.data = trackDraftDto(*track);
                    trackSnapshot.data.clips.clear();
                    for (const auto *clip : track->clips()) {
                        ClipSnapshotDto clipSnapshot{ClipId(clip->id()), trackSnapshot.id,
                                                     clipDraftDto(*clip)};
                        trackSnapshot.clips.append(std::move(clipSnapshot));
                    }
                    result.tracks.append(std::move(trackSnapshot));
                }
                return AutomationResult<ProjectSnapshotDto>(std::move(result));
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::insertTrack(const CommandContext &context, const qsizetype index,
                                             const TrackDraftDto &trackDraft) {
        return insertTracks(context, index, {trackDraft});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::insertTracks(const CommandContext &context, const qsizetype index,
                                              const QList<TrackDraftDto> &trackDrafts) {
        const auto requestFingerprint = context.idempotencyKey.isEmpty()
                                            ? QByteArray{}
                                            : trackInsertFingerprint(index, trackDrafts);
        return m_dispatcher.dispatchIdempotentDocumentCommand(
            OperationIds::tracks::insert, context, requestFingerprint,
            [this, index, trackDrafts](DocumentSession &session, const bool validateOnly) {
                auto *model = session.model();
                if (!model)
                    return AutomationResult<MutationResult>(invalidModelError());
                if (index < 0 || index > model->tracks().size()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("index"), QStringLiteral("Track index is out of range")));
                }
                for (const auto &trackDraft : trackDrafts) {
                    auto validation = validate(trackDraft);
                    if (!validation)
                        return AutomationResult<MutationResult>(validation.getError());
                }
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, !trackDrafts.isEmpty()));
                if (trackDrafts.isEmpty())
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                QList<CreatedObjectRef> createdObjects;
                QList<ObjectRef> affected;
                auto actions = std::make_unique<TrackActions>();
                for (qsizetype offset = 0; offset < trackDrafts.size(); ++offset) {
                    auto track =
                        buildTrack(trackDrafts.at(offset), model->timeline(), &createdObjects);
                    affected.append({ObjectKind::Track, track->id()});
                    actions->insertTrack(track.release(), index + offset, model,
                                         trackDrafts.at(offset).resolveColorIndex);
                }
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            },
            {RevisionField::documentEdits()});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::removeTracks(const CommandContext &context,
                                              QList<TrackId> trackIds) {
        std::sort(trackIds.begin(), trackIds.end(), [](const TrackId left, const TrackId right) {
            return left.value() < right.value();
        });
        const auto hasDuplicate =
            std::adjacent_find(trackIds.cbegin(), trackIds.cend()) != trackIds.cend();
        QList<int> rawIds;
        rawIds.reserve(trackIds.size());
        for (const auto id : trackIds)
            rawIds.append(id.value());
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::tracks::remove, context,
            [this, trackIds = std::move(trackIds), hasDuplicate](DocumentSession &session,
                                                                 const bool validateOnly) {
                if (hasDuplicate) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("track_ids"), QStringLiteral("Track IDs must be unique")));
                }
                QList<Track *> tracks;
                QList<ObjectRef> affected;
                for (const auto id : trackIds) {
                    auto resolved = m_objects.track(session, id);
                    if (!resolved)
                        return AutomationResult<MutationResult>(resolved.getError());
                    tracks.append(resolved.get());
                    affected.append({ObjectKind::Track, id.value()});
                }
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, !tracks.isEmpty(), affected));
                if (tracks.isEmpty())
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<TrackActions>();
                actions->removeTracks(tracks, session.model());
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::moveTrack(const CommandContext &context, const TrackId trackId,
                                           const qsizetype targetIndex) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::tracks::move, context,
            [this, trackId, targetIndex](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.track(session, trackId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *model = session.model();
                const auto currentIndex = model->tracks().indexOf(resolved.get());
                if (targetIndex < 0 || targetIndex > model->tracks().size()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("target_index"),
                        QStringLiteral("Target track index is out of range")));
                }
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Track, trackId.value()}
                };
                const bool changed = targetIndex != currentIndex && targetIndex != currentIndex + 1;
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<TrackActions>();
                actions->moveTrack(currentIndex, targetIndex, model);
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::moveTracks(const CommandContext &context, QList<TrackId> trackIds,
                                            const qsizetype targetIndex) {
        QList<int> rawIds;
        rawIds.reserve(trackIds.size() + 1);
        for (const auto id : trackIds)
            rawIds.append(id.value());
        rawIds.append(static_cast<int>(targetIndex));
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::tracks::move, context,
            [this, trackIds = std::move(trackIds), targetIndex](DocumentSession &session,
                                                                const bool validateOnly) {
                auto *model = session.model();
                if (targetIndex < 0 || targetIndex > model->tracks().size()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("target_index"),
                        QStringLiteral("Target track index is out of range")));
                }
                QSet<int> selected;
                QList<Track *> moving;
                for (const auto id : trackIds) {
                    if (selected.contains(id.value())) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("track_ids"),
                            QStringLiteral("Track IDs must be unique")));
                    }
                    auto track = m_objects.track(session, id);
                    if (!track)
                        return AutomationResult<MutationResult>(track.getError());
                    selected.insert(id.value());
                    moving.append(track.get());
                }
                std::sort(moving.begin(), moving.end(),
                          [model](const Track *left, const Track *right) {
                              return model->tracks().indexOf(const_cast<Track *>(left)) <
                                     model->tracks().indexOf(const_cast<Track *>(right));
                          });
                QList<Track *> desired = model->tracks();
                qsizetype adjustedTarget = targetIndex;
                for (auto *track : moving) {
                    const auto index = desired.indexOf(track);
                    if (index >= 0 && index < adjustedTarget)
                        --adjustedTarget;
                    desired.removeOne(track);
                }
                adjustedTarget = qBound<qsizetype>(0, adjustedTarget, desired.size());
                for (qsizetype index = 0; index < moving.size(); ++index)
                    desired.insert(adjustedTarget + index, moving.at(index));
                const bool changed = desired != model->tracks();
                QList<ObjectRef> affected;
                for (const auto id : trackIds)
                    affected.append({ObjectKind::Track, id.value()});
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                auto simulated = model->tracks();
                auto actions = std::make_unique<TrackActions>();
                for (qsizetype finalIndex = 0; finalIndex < desired.size(); ++finalIndex) {
                    auto *track = desired.at(finalIndex);
                    const auto currentIndex = simulated.indexOf(track);
                    if (currentIndex == finalIndex)
                        continue;
                    const auto insertionIndex =
                        finalIndex > currentIndex ? finalIndex + 1 : finalIndex;
                    actions->moveTrack(currentIndex, insertionIndex, model);
                    simulated.move(currentIndex, finalIndex);
                }
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setTrackProperties(const CommandContext &context,
                                                    const TrackPropertiesDto &properties) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::tracks::set_properties, context,
            [this, properties](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.track(session, properties.id);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                if (!std::isfinite(properties.gain) || !std::isfinite(properties.pan)) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("properties.control"),
                        QStringLiteral("Track control is invalid")));
                }
                auto *track = resolved.get();
                const Track::TrackProperties oldProperties(*track);
                const auto written = trackFields({properties.id, properties.name, properties.gain,
                                                  properties.pan, properties.mute, properties.solo},
                                                 &oldProperties);
                const bool changed = !written.isEmpty();
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Track, properties.id.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                auto newProperties = oldProperties;
                newProperties.name = properties.name;
                newProperties.gain = properties.gain;
                newProperties.pan = properties.pan;
                newProperties.mute = properties.mute;
                newProperties.solo = properties.solo;
                auto actions = std::make_unique<TrackActions>();
                actions->editTrackProperties(oldProperties, newProperties, track);
                return m_committer.commit(session, std::move(actions), affected, {}, written);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::patchTrackProperties(const CommandContext &context,
                                                      const TrackPropertiesPatchDto &patch) {
        return patchTrackProperties(OperationIds::tracks::set_properties, context, patch);
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::renameTrack(const CommandContext &context, const TrackId trackId,
                                             const QString &name) {
        return patchTrackProperties(OperationIds::tracks::rename, context,
                                    {.id = trackId, .name = name});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setTrackGain(const CommandContext &context, const TrackId trackId,
                                              const double gain) {
        return patchTrackProperties(OperationIds::tracks::set_gain, context,
                                    {.id = trackId, .gain = gain});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setTrackPan(const CommandContext &context, const TrackId trackId,
                                             const double pan) {
        return patchTrackProperties(OperationIds::tracks::set_pan, context,
                                    {.id = trackId, .pan = pan});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setTrackMute(const CommandContext &context, const TrackId trackId,
                                              const bool mute) {
        return patchTrackProperties(OperationIds::tracks::set_mute, context,
                                    {.id = trackId, .mute = mute});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setTrackSolo(const CommandContext &context, const TrackId trackId,
                                              const bool solo) {
        return patchTrackProperties(OperationIds::tracks::set_solo, context,
                                    {.id = trackId, .solo = solo});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::patchTrackProperties(const OperationId &operationId,
                                                      const CommandContext &context,
                                                      const TrackPropertiesPatchDto &patch) {
        const auto fields = trackFields(patch);
        return m_dispatcher.dispatchDocumentCommand(
            operationId, context,
            [this, patch](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.track(session, patch.id);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *track = resolved.get();
                const Track::TrackProperties previous(*track);
                auto next = previous;
                if (patch.name)
                    next.name = *patch.name;
                if (patch.gain)
                    next.gain = *patch.gain;
                if (patch.pan)
                    next.pan = *patch.pan;
                if (patch.mute)
                    next.mute = *patch.mute;
                if (patch.solo)
                    next.solo = *patch.solo;
                if (!std::isfinite(next.gain) || !std::isfinite(next.pan) || next.pan < -1.0 ||
                    next.pan > 1.0) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("properties"), QStringLiteral("Track control is invalid")));
                }
                const bool changed = previous != next;
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Track, patch.id.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<TrackActions>();
                actions->editTrackProperties(previous, next, track);
                return m_committer.commit(session, std::move(actions), affected, {},
                                          trackFields(patch, &previous));
            },
            fields);
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setTrackColor(const CommandContext &context, const TrackId trackId,
                                               const int colorIndex) {
        const RevisionScope fields{RevisionField::track(trackId, RevisionPart::Color)};
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::tracks::set_color, context,
            [this, trackId, colorIndex, fields](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.track(session, trackId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                if (colorIndex < 0 || colorIndex >= AutomationWire::TrackPaletteColorCount) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("color_index"), QStringLiteral("Color index is invalid")));
                }
                auto *track = resolved.get();
                const bool changed = track->colorIndex() != colorIndex;
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Track, trackId.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                const Track::TrackProperties oldProperties(*track);
                auto newProperties = oldProperties;
                newProperties.colorIndex = colorIndex;
                auto actions = std::make_unique<TrackActions>();
                actions->editTrackProperties(oldProperties, newProperties, track);
                return m_committer.commit(session, std::move(actions), affected, {}, fields);
            },
            fields);
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::insertClips(const CommandContext &context,
                                             const QList<ClipInsertDto> &clips) {
        const auto requestFingerprint =
            context.idempotencyKey.isEmpty() ? QByteArray{} : fingerprint(clips);
        return m_dispatcher.dispatchIdempotentDocumentCommand(
            OperationIds::clips::insert, context, requestFingerprint,
            [this, clips](DocumentSession &session, const bool validateOnly) {
                QList<Track *> tracks;
                tracks.reserve(clips.size());
                for (const auto &item : clips) {
                    auto track = m_objects.track(session, item.trackId);
                    if (!track)
                        return AutomationResult<MutationResult>(track.getError());
                    auto validation = validate(item.clip);
                    if (!validation)
                        return AutomationResult<MutationResult>(validation.getError());
                    tracks.append(track.get());
                }
                auto clientRefValidation = validateClientRefs(clips);
                if (!clientRefValidation)
                    return AutomationResult<MutationResult>(clientRefValidation.getError());
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, !clips.isEmpty()));
                if (clips.isEmpty())
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                std::vector<std::unique_ptr<Clip>> ownedClips;
                ownedClips.reserve(static_cast<size_t>(clips.size()));
                QList<ObjectRef> affected;
                QList<CreatedObjectRef> createdObjects;
                for (int index = 0; index < clips.size(); ++index) {
                    auto clip = buildClip(clips.at(index).clip, tracks.at(index),
                                          session.model()->timeline(), &createdObjects);
                    affected.append({ObjectKind::Clip, clip->id()});
                    ownedClips.push_back(std::move(clip));
                }
                auto actions = std::make_unique<ClipActions>();
                actions->insertClips(std::move(ownedClips), tracks);
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            },
            {RevisionField::documentEdits()});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::commitBatchImport(const CommandContext &context,
                                                   const BatchImportDraftDto &batch) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::imports::commit_batch, context,
            [this, batch](DocumentSession &session, const bool validateOnly) {
                auto *model = session.model();
                if (!model)
                    return AutomationResult<MutationResult>(invalidModelError());
                if (batch.timeline.tempos().isEmpty() ||
                    batch.timeline.timeSignatures().isEmpty()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("timeline"),
                        QStringLiteral("Import timeline is incomplete")));
                }

                QList<Track *> existingTracks;
                existingTracks.reserve(batch.items.size());
                for (const auto &item : batch.items) {
                    if (item.clips.isEmpty()) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("items.clips"),
                            QStringLiteral("An import item must contain at least one clip")));
                    }
                    if (item.existingTrackId) {
                        auto track = m_objects.track(session, *item.existingTrackId);
                        if (!track)
                            return AutomationResult<MutationResult>(track.getError());
                        existingTracks.append(track.get());
                    } else {
                        auto trackValidation = validate(item.newTrack);
                        if (!trackValidation)
                            return AutomationResult<MutationResult>(trackValidation.getError());
                        existingTracks.append(nullptr);
                    }
                    for (const auto &clip : item.clips) {
                        auto clipValidation = validate(clip);
                        if (!clipValidation)
                            return AutomationResult<MutationResult>(clipValidation.getError());
                    }
                }
                auto clientRefValidation = validateClientRefs(batch);
                if (!clientRefValidation)
                    return AutomationResult<MutationResult>(clientRefValidation.getError());

                const bool timelineChanged =
                    model->timeline().tempos() != batch.timeline.tempos() ||
                    model->timeline().timeSignatures() != batch.timeline.timeSignatures();
                const bool changed = timelineChanged || !batch.items.isEmpty();
                if (validateOnly)
                    return AutomationResult<MutationResult>(m_committer.preview(session, changed));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                std::vector<BatchImportActions::Item> actionsItems;
                QList<ObjectRef> affected;
                QList<CreatedObjectRef> createdObjects;
                for (int index = 0; index < batch.items.size(); ++index) {
                    const auto &item = batch.items.at(index);
                    if (item.existingTrackId) {
                        auto *targetTrack = existingTracks.at(index);
                        for (const auto &clipDraft : item.clips) {
                            auto clip =
                                buildClip(clipDraft, targetTrack, batch.timeline, &createdObjects);
                            affected.append({ObjectKind::Clip, clip->id()});
                            actionsItems.push_back({std::move(clip), targetTrack, nullptr});
                        }
                        continue;
                    }

                    auto trackDraft = item.newTrack;
                    trackDraft.clips.clear();
                    auto track = buildTrack(trackDraft, batch.timeline, &createdObjects);
                    affected.append({ObjectKind::Track, track->id()});
                    for (const auto &clipDraft : item.clips) {
                        auto clip =
                            buildClip(clipDraft, track.get(), batch.timeline, &createdObjects);
                        affected.append({ObjectKind::Clip, clip->id()});
                        track->insertClip(clip.release());
                    }
                    actionsItems.push_back({nullptr, nullptr, std::move(track)});
                }

                auto actions = std::unique_ptr<BatchImportActions>(BatchImportActions::build(
                    model->timeline().tempos(), batch.timeline.tempos(),
                    model->timeline().timeSignatures(), batch.timeline.timeSignatures(),
                    std::move(actionsItems), model));
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::removeClips(const CommandContext &context, QList<ClipId> clipIds) {
        std::sort(clipIds.begin(), clipIds.end(), [](const ClipId left, const ClipId right) {
            return left.value() < right.value();
        });
        const auto hasDuplicate =
            std::adjacent_find(clipIds.cbegin(), clipIds.cend()) != clipIds.cend();
        QList<int> rawIds;
        rawIds.reserve(clipIds.size());
        for (const auto id : clipIds)
            rawIds.append(id.value());
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::remove, context,
            [this, clipIds = std::move(clipIds), hasDuplicate](DocumentSession &session,
                                                               const bool validateOnly) {
                if (hasDuplicate) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("clip_ids"), QStringLiteral("Clip IDs must be unique")));
                }
                QList<Clip *> clips;
                QList<Track *> tracks;
                QList<ObjectRef> affected;
                for (const auto id : clipIds) {
                    auto resolved = m_objects.clip(session, id);
                    if (!resolved)
                        return AutomationResult<MutationResult>(resolved.getError());
                    clips.append(resolved.get().clip);
                    tracks.append(resolved.get().track);
                    affected.append({ObjectKind::Clip, id.value()});
                }
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, !clips.isEmpty(), affected));
                if (clips.isEmpty())
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<ClipActions>();
                actions->removeClips(clips, tracks);
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setClipProperties(const CommandContext &context,
                                                   const ClipPropertiesDto &properties,
                                                   const std::optional<TrackId> targetTrackId) {
        return setClipProperties(OperationIds::clips::set_properties, context, properties,
                                 targetTrackId);
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::duplicateClips(const CommandContext &context,
                                                QList<ClipId> clipIds,
                                                const ClipDuplicateDestinationDto &destination) {
        const auto requestFingerprint = context.idempotencyKey.isEmpty()
                                            ? QByteArray{}
                                            : clipDuplicateFingerprint(clipIds, destination);
        return m_dispatcher.dispatchIdempotentDocumentCommand(
            OperationIds::clips::duplicate, context, requestFingerprint,
            [this, clipIds = std::move(clipIds), destination](DocumentSession &session,
                                                              const bool validateOnly) {
                if (clipIds.isEmpty())
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                QSet<int> seen;
                QList<ResolvedClip> sources;
                int minimumStart = std::numeric_limits<int>::max();
                for (const auto id : clipIds) {
                    if (seen.contains(id.value())) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("clip_ids"), QStringLiteral("Clip IDs must be unique")));
                    }
                    seen.insert(id.value());
                    auto resolved = m_objects.clip(session, id);
                    if (!resolved)
                        return AutomationResult<MutationResult>(resolved.getError());
                    sources.append(resolved.get());
                    minimumStart = std::min(minimumStart, resolved.get().clip->start());
                }
                Track *fixedTarget = nullptr;
                if (destination.targetTrackId) {
                    auto target = m_objects.track(session, *destination.targetTrackId);
                    if (!target)
                        return AutomationResult<MutationResult>(target.getError());
                    fixedTarget = target.get();
                }
                if (destination.targetStart < 0) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("destination.target_start"),
                        QStringLiteral("Destination start must be non-negative")));
                }
                const auto delta = static_cast<qint64>(destination.targetStart) - minimumStart;
                QList<ClipPropertiesDto> translated;
                translated.reserve(sources.size());
                for (const auto &source : sources) {
                    auto properties = clipDraftDto(*source.clip).properties;
                    const auto translatedStart = static_cast<qint64>(properties.start) + delta;
                    if (translatedStart < std::numeric_limits<int>::min() ||
                        translatedStart > std::numeric_limits<int>::max()) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("destination.target_start"),
                            QStringLiteral("Translated clip range is out of bounds")));
                    }
                    properties.start = static_cast<int>(translatedStart);
                    if (!validClipProperties(properties)) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("destination.target_start"),
                            QStringLiteral("Translated clip range is out of bounds")));
                    }
                    translated.append(properties);
                }
                if (validateOnly)
                    return AutomationResult<MutationResult>(m_committer.preview(session, true));

                QList<Track *> targets;
                QList<ObjectRef> affected;
                QList<CreatedObjectRef> createdObjects;
                std::vector<std::unique_ptr<Clip>> owned;
                qsizetype duplicateIndex = 0;
                for (qsizetype sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex) {
                    const auto &source = sources.at(sourceIndex);
                    auto draft = duplicateClipDraft(
                        *source.clip, translated.at(sourceIndex),
                        QStringLiteral("duplicate_clip_%1").arg(duplicateIndex++));
                    auto *target = fixedTarget ? fixedTarget : source.track;
                    auto clip = buildClip(draft, target, session.model()->timeline(),
                                          &createdObjects);
                    targets.append(target);
                    affected.append({ObjectKind::Clip, clip->id()});
                    owned.push_back(std::move(clip));
                }
                auto actions = std::make_unique<ClipActions>();
                actions->insertClips(std::move(owned), targets);
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::duplicateClipsAt(const CommandContext &context,
                                                  const QList<ClipDuplicateTargetDto> &targets) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::duplicate, context,
            [this, targets](DocumentSession &session, const bool validateOnly) {
                if (targets.isEmpty())
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                QSet<int> seen;
                struct PreparedDuplicate {
                    const Clip *source = nullptr;
                    Track *target = nullptr;
                    ClipPropertiesDto geometry;
                };
                QList<PreparedDuplicate> prepared;
                prepared.reserve(targets.size());
                for (const auto &target : targets) {
                    if (seen.contains(target.sourceId.value())) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("targets"), QStringLiteral("Clip IDs must be unique")));
                    }
                    seen.insert(target.sourceId.value());
                    auto resolved = m_objects.clip(session, target.sourceId);
                    if (!resolved)
                        return AutomationResult<MutationResult>(resolved.getError());
                    PreparedDuplicate item{resolved.get().clip, resolved.get().track,
                                           target.properties};
                    if (target.targetTrackId) {
                        auto track = m_objects.track(session, *target.targetTrackId);
                        if (!track)
                            return AutomationResult<MutationResult>(track.getError());
                        item.target = track.get();
                    }
                    item.geometry.id = {};
                    if (!validClipProperties(item.geometry)) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("targets.properties"),
                            QStringLiteral("Duplicated clip range is out of bounds")));
                    }
                    prepared.append(item);
                }
                if (validateOnly)
                    return AutomationResult<MutationResult>(m_committer.preview(session, true));

                QList<Track *> copiedTracks;
                QList<ObjectRef> affected;
                QList<CreatedObjectRef> createdObjects;
                std::vector<std::unique_ptr<Clip>> owned;
                qsizetype duplicateIndex = 0;
                for (const auto &item : prepared) {
                    auto draft = duplicateClipDraft(
                        *item.source, item.geometry,
                        QStringLiteral("duplicate_clip_%1").arg(duplicateIndex++));
                    auto clip = buildClip(draft, item.target, session.model()->timeline(),
                                          &createdObjects);
                    copiedTracks.append(item.target);
                    affected.append({ObjectKind::Clip, clip->id()});
                    owned.push_back(std::move(clip));
                }
                auto actions = std::make_unique<ClipActions>();
                actions->insertClips(std::move(owned), copiedTracks);
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::moveClips(const CommandContext &context,
                                           const QList<ClipMoveDto> &moves) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::move, context,
            [this, moves](DocumentSession &session, const bool validateOnly) {
                QSet<int> seen;
                struct PreparedMove {
                    ResolvedClip resolved;
                    Track *target = nullptr;
                    Clip::ClipCommonProperties previous;
                    Clip::ClipCommonProperties next;
                };
                QList<PreparedMove> prepared;
                QList<ObjectRef> affected;
                bool changed = false;
                for (const auto &move : moves) {
                    if (seen.contains(move.id.value())) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("moves"), QStringLiteral("Clip IDs must be unique")));
                    }
                    seen.insert(move.id.value());
                    if (move.start < 0) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("moves.start"),
                            QStringLiteral("Clip start must be non-negative")));
                    }
                    auto resolved = m_objects.clip(session, move.id);
                    if (!resolved)
                        return AutomationResult<MutationResult>(resolved.getError());
                    auto target = m_objects.track(session, move.targetTrackId);
                    if (!target)
                        return AutomationResult<MutationResult>(target.getError());
                    PreparedMove item{resolved.get(),
                                      target.get(),
                                      Clip::ClipCommonProperties(*resolved.get().clip),
                                      {}};
                    item.next = item.previous;
                    if (auto *audio = qobject_cast<AudioClip *>(resolved.get().clip);
                        audio && audio->hasRealTimeAnchor()) {
                        auto drag = AudioClipDragState::begin(
                            audio->trimStartMs(), audio->playLengthMs(), audio->materialLengthMs(),
                            item.previous.start + item.previous.clipStart,
                            item.previous.start + item.previous.clipStart,
                            session.model()->timeline());
                        drag.moveTo(move.start, item.next, session.model()->timeline());
                        drag.writeTruth(item.next);
                    } else {
                        item.next.start = move.start - item.next.clipStart;
                    }
                    if (!validClipProperties(toDto(item.next))) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("moves.start"),
                            QStringLiteral("Moved clip range is out of bounds")));
                    }
                    changed |= item.target != item.resolved.track ||
                               !clipPropertiesEqual(item.previous, toDto(item.next));
                    affected.append({ObjectKind::Clip, move.id.value()});
                    prepared.append(std::move(item));
                }
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                auto actions = std::make_unique<ClipActions>();
                QList<ClipPropertyEdit> edits;
                edits.reserve(prepared.size());
                for (const auto &item : prepared)
                    edits.append({item.previous, item.next, item.resolved.clip, item.resolved.track,
                                  item.target});
                actions->editClips(edits);
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::moveClipsWithNewTrack(
        const CommandContext &context, const TrackDraftDto &newTrack,
        const QList<ClipStartDto> &intoNewTrack, const QList<ClipMoveDto> &ontoExistingTracks) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::move_into_new_track, context,
            [this, newTrack, intoNewTrack,
             ontoExistingTracks](DocumentSession &session, const bool validateOnly) {
                auto *model = session.model();
                if (!model)
                    return AutomationResult<MutationResult>(invalidModelError());
                if (intoNewTrack.isEmpty()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("moves"),
                        QStringLiteral("A move into the new track is required")));
                }
                const auto trackValidation = validate(newTrack);
                if (!trackValidation)
                    return AutomationResult<MutationResult>(trackValidation.getError());

                // The new track is appended at the tail, which is the row the
                // gesture dropped onto.
                const qsizetype newTrackIndex = model->tracks().size();

                struct PreparedMove {
                    ResolvedClip resolved;
                    Track *target = nullptr;
                    Clip::ClipCommonProperties previous;
                    Clip::ClipCommonProperties next;
                };
                QSet<int> seen;
                QList<PreparedMove> intoNew;
                QList<PreparedMove> ontoExisting;
                QList<ObjectRef> affected;

                const auto prepare = [&](const ClipId clipId, const int start,
                                         const std::optional<TrackId> targetTrackId,
                                         PreparedMove &prepared) -> std::optional<AutomationError> {
                    if (seen.contains(clipId.value())) {
                        return AutomationError::invalidArgument(QStringLiteral("moves"),
                                                               QStringLiteral(
                                                                   "Clip IDs must be unique"));
                    }
                    seen.insert(clipId.value());
                    if (start < 0) {
                        return AutomationError::invalidArgument(
                            QStringLiteral("moves.start"),
                            QStringLiteral("Clip start must be non-negative"));
                    }
                    auto resolved = m_objects.clip(session, clipId);
                    if (!resolved)
                        return resolved.getError();
                    Track *target = nullptr;
                    if (targetTrackId) {
                        auto targetResult = m_objects.track(session, *targetTrackId);
                        if (!targetResult)
                            return targetResult.getError();
                        target = targetResult.get();
                    }
                    prepared.resolved = resolved.get();
                    prepared.target = target;
                    prepared.previous = Clip::ClipCommonProperties(*prepared.resolved.clip);
                    prepared.next = prepared.previous;
                    if (auto *audio = qobject_cast<AudioClip *>(prepared.resolved.clip);
                        audio && audio->hasRealTimeAnchor()) {
                        auto drag = AudioClipDragState::begin(
                            audio->trimStartMs(), audio->playLengthMs(),
                            audio->materialLengthMs(),
                            prepared.previous.start + prepared.previous.clipStart,
                            prepared.previous.start + prepared.previous.clipStart,
                            session.model()->timeline());
                        drag.moveTo(start, prepared.next, session.model()->timeline());
                        drag.writeTruth(prepared.next);
                    } else {
                        prepared.next.start = start - prepared.next.clipStart;
                    }
                    if (!validClipProperties(toDto(prepared.next))) {
                        return AutomationError::invalidArgument(
                            QStringLiteral("moves.start"),
                            QStringLiteral("Moved clip range is out of bounds"));
                    }
                    affected.append({ObjectKind::Clip, clipId.value()});
                    return std::nullopt;
                };

                intoNew.reserve(intoNewTrack.size());
                ontoExisting.reserve(ontoExistingTracks.size());
                for (const auto &move : intoNewTrack) {
                    PreparedMove prepared;
                    if (const auto error = prepare(move.id, move.start, std::nullopt, prepared))
                        return AutomationResult<MutationResult>(*error);
                    intoNew.append(std::move(prepared));
                }
                for (const auto &move : ontoExistingTracks) {
                    PreparedMove prepared;
                    if (const auto error =
                            prepare(move.id, move.start, move.targetTrackId, prepared))
                        return AutomationResult<MutationResult>(*error);
                    ontoExisting.append(std::move(prepared));
                }

                // Creating the track is a change by itself, so this command is
                // never an empty history entry.
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, true, affected));

                QList<CreatedObjectRef> createdObjects;
                auto track = buildTrack(newTrack, model->timeline(), &createdObjects);
                auto *rawTrack = track.get();
                affected.append({ObjectKind::Track, rawTrack->id()});

                QList<ClipPropertyEdit> edits;
                edits.reserve(intoNew.size() + ontoExisting.size());
                for (const auto &item : intoNew)
                    edits.append({item.previous, item.next, item.resolved.clip,
                                  item.resolved.track, rawTrack});
                for (const auto &item : ontoExisting)
                    edits.append({item.previous, item.next, item.resolved.clip,
                                  item.resolved.track, item.target});

                auto actions = std::unique_ptr<MoveClipsWithNewTrackActions>(
                    MoveClipsWithNewTrackActions::build(track.release(), newTrackIndex, model,
                                                        newTrack.resolveColorIndex, edits));
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::resizeClipLeft(const CommandContext &context, const ClipId clipId,
                                                const int start) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::resize_left, context,
            [this, clipId, start](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.clip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = resolved.get().clip;
                const Clip::ClipCommonProperties previous(*clip);
                auto next = previous;
                const auto right = previous.start + previous.clipStart + previous.clipLen;
                bool accepted = false;
                if (auto *audio = qobject_cast<AudioClip *>(clip);
                    audio && audio->hasRealTimeAnchor()) {
                    auto drag = AudioClipDragState::begin(
                        audio->trimStartMs(), audio->playLengthMs(), audio->materialLengthMs(),
                        previous.start + previous.clipStart, previous.start + previous.clipStart,
                        session.model()->timeline());
                    accepted =
                        drag.resizeLeftTo(start, right, 1, next, session.model()->timeline());
                    if (accepted)
                        drag.writeTruth(next);
                } else {
                    accepted = ClipResizeUtils::updateLeftEdge(next, start, 1);
                }
                if (!accepted) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("start"), QStringLiteral("Clip left edge is invalid")));
                }
                const bool changed = !clipPropertiesEqual(previous, toDto(next));
                const QList<ObjectRef> affected{
                    {ObjectKind::Clip, clipId.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<ClipActions>();
                if (clip->clipType() == Clip::Audio) {
                    actions->editAudioClipProperties({previous}, {next},
                                                     {static_cast<AudioClip *>(clip)},
                                                     {resolved.get().track});
                } else {
                    actions->editSingingClipProperties({previous}, {next},
                                                       {static_cast<SingingClip *>(clip)},
                                                       {resolved.get().track});
                }
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::resizeClipRight(const CommandContext &context, const ClipId clipId,
                                                 const int end) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::resize_right, context,
            [this, clipId, end](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.clip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = resolved.get().clip;
                const Clip::ClipCommonProperties previous(*clip);
                auto next = previous;
                const auto left = previous.start + previous.clipStart;
                bool accepted = false;
                if (auto *audio = qobject_cast<AudioClip *>(clip);
                    audio && audio->hasRealTimeAnchor()) {
                    auto drag = AudioClipDragState::begin(
                        audio->trimStartMs(), audio->playLengthMs(), audio->materialLengthMs(),
                        left, left, session.model()->timeline());
                    accepted = drag.resizeRightTo(end, left, 1, next, session.model()->timeline());
                    if (accepted)
                        drag.writeTruth(next);
                } else {
                    auto contentLength = previous.length;
                    const auto *singing = qobject_cast<SingingClip *>(clip);
                    if (singing) {
                        contentLength = ClipResizeUtils::furthestContentEnd(
                            singing->notes().begin(), singing->notes().end(),
                            AppGlobal::ticksPerWholeNote,
                            [](const Note *note) { return note->localStart() + note->length(); });
                    }
                    accepted = ClipResizeUtils::updateRightEdge(next, end - left, 1,
                                                                singing != nullptr, contentLength);
                }
                if (!accepted) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("end"), QStringLiteral("Clip right edge is invalid")));
                }
                const bool changed = !clipPropertiesEqual(previous, toDto(next));
                const QList<ObjectRef> affected{
                    {ObjectKind::Clip, clipId.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<ClipActions>();
                if (clip->clipType() == Clip::Audio) {
                    actions->editAudioClipProperties({previous}, {next},
                                                     {static_cast<AudioClip *>(clip)},
                                                     {resolved.get().track});
                } else {
                    actions->editSingingClipProperties({previous}, {next},
                                                       {static_cast<SingingClip *>(clip)},
                                                       {resolved.get().track});
                }
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::splitClip(const CommandContext &context,
                                                                        const ClipId clipId,
                                                                        const int splitTick) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::split, context,
            [this, clipId, splitTick](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.clip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = resolved.get().clip;
                const Clip::ClipCommonProperties previous(*clip);
                const auto visibleStart = previous.start + previous.clipStart;
                const auto visibleEnd = visibleStart + previous.clipLen;
                if (splitTick <= visibleStart || splitTick >= visibleEnd) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("split_tick"),
                        QStringLiteral("Split tick must fall strictly inside the clip")));
                }

                // Left half: shrink the original's visible right edge to the split tick
                auto next = previous;
                bool accepted = false;
                if (auto *audio = qobject_cast<AudioClip *>(clip);
                    audio && audio->hasRealTimeAnchor()) {
                    auto drag = AudioClipDragState::begin(
                        audio->trimStartMs(), audio->playLengthMs(), audio->materialLengthMs(),
                        visibleStart, visibleStart, session.model()->timeline());
                    accepted = drag.resizeRightTo(splitTick, visibleStart, 1, next,
                                                  session.model()->timeline());
                    if (accepted)
                        drag.writeTruth(next);
                } else {
                    auto contentLength = previous.length;
                    const auto *singing = qobject_cast<SingingClip *>(clip);
                    if (singing) {
                        contentLength = ClipResizeUtils::furthestContentEnd(
                            singing->notes().begin(), singing->notes().end(),
                            AppGlobal::ticksPerWholeNote,
                            [](const Note *note) { return note->localStart() + note->length(); });
                    }
                    accepted = ClipResizeUtils::updateRightEdge(next, splitTick - visibleStart, 1,
                                                                singing != nullptr, contentLength);
                }
                if (!accepted || !validClipProperties(toDto(next))) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("split_tick"),
                        QStringLiteral("Split tick produces an invalid left part")));
                }

                // Right half: duplicate the clip and move its visible left edge to the split tick
                auto right = previous;
                const auto *audio = qobject_cast<const AudioClip *>(clip);
                if (audio && audio->hasRealTimeAnchor()) {
                    auto drag = AudioClipDragState::begin(
                        audio->trimStartMs(), audio->playLengthMs(), audio->materialLengthMs(),
                        visibleStart, visibleStart, session.model()->timeline());
                    accepted = drag.resizeLeftTo(splitTick, visibleEnd, 1, right,
                                                 session.model()->timeline());
                    if (accepted)
                        drag.writeTruth(right);
                } else {
                    accepted = ClipResizeUtils::updateLeftEdge(right, splitTick, 1);
                }
                if (!accepted || !validClipProperties(toDto(right))) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("split_tick"),
                        QStringLiteral("Split tick produces an invalid right part")));
                }

                if (validateOnly)
                    return AutomationResult<MutationResult>(m_committer.preview(session, true));

                auto draft = clipDraftDto(*clip);
                draft.clientRef = QStringLiteral("gui-split-clip");
                draft.properties = toDto(right);
                for (auto &keyframe : draft.ownSpeakerMixData.dynamicKeyframes)
                    keyframe.id = IdGenerator::instance()->next();
                for (auto &parameter : draft.params) {
                    for (auto &curve : parameter.curves) {
                        curve.id = {};
                        for (auto &node : curve.nodes)
                            node.id = {};
                    }
                }
                QList<CreatedObjectRef> createdObjects;
                auto newClip =
                    buildClip(draft, resolved.get().track, session.model()->timeline(),
                              &createdObjects);

                const QList<ObjectRef> affected{
                    {ObjectKind::Clip, clipId.value()},
                    {ObjectKind::Clip, newClip->id()}
                };
                auto actions = std::make_unique<ClipActions>();
                actions->splitClip(previous, next, clip, std::move(newClip), resolved.get().track);
                return m_committer.commit(session, std::move(actions), affected,
                                          std::move(createdObjects));
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::setClipProperties(
        const OperationId &operationId, const CommandContext &context,
        const ClipPropertiesDto &properties, const std::optional<TrackId> targetTrackId) {
        return m_dispatcher.dispatchDocumentCommand(
            operationId, context,
            [this, properties, targetTrackId](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.clip(session, properties.id);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                if (!validClipProperties(properties)) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("properties"),
                        QStringLiteral("Clip geometry or gain is invalid")));
                }
                auto *targetTrack = resolved.get().track;
                if (targetTrackId) {
                    auto target = m_objects.track(session, *targetTrackId);
                    if (!target)
                        return AutomationResult<MutationResult>(target.getError());
                    targetTrack = target.get();
                }
                auto *clip = resolved.get().clip;
                const Clip::ClipCommonProperties oldProperties(*clip);
                const bool trackChanged = targetTrack != resolved.get().track;
                const bool propertiesChanged = !clipPropertiesEqual(oldProperties, properties);
                const bool changed = trackChanged || propertiesChanged;
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Clip, properties.id.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                auto actions = std::make_unique<ClipActions>();
                const auto newProperties = toModelProperties(properties);
                if (trackChanged) {
                    actions->moveClipToTrack(oldProperties, newProperties, clip,
                                             resolved.get().track, targetTrack);
                } else if (clip->clipType() == Clip::Audio) {
                    actions->editAudioClipProperties({oldProperties}, {newProperties},
                                                     {static_cast<AudioClip *>(clip)},
                                                     {resolved.get().track});
                } else {
                    actions->editSingingClipProperties({oldProperties}, {newProperties},
                                                       {static_cast<SingingClip *>(clip)},
                                                       {resolved.get().track});
                }
                const auto written =
                    trackChanged ? RevisionScope{} : changedClipFields(oldProperties, properties);
                return m_committer.commit(session, std::move(actions), affected, {}, written);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setClipsProperties(const CommandContext &context,
                                                    const QList<ClipPropertiesDto> &properties) {
        // One dispatch for the whole batch: a gesture that edits several clips has to stay a single
        // history entry, so it cannot be a loop over the single-clip command above.
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::clips::set_properties, context,
            [this, properties](DocumentSession &session, const bool validateOnly) {
                auto ordered = properties;
                std::sort(ordered.begin(), ordered.end(),
                          [](const ClipPropertiesDto &left, const ClipPropertiesDto &right) {
                              return left.id.value() < right.id.value();
                          });
                const bool hasDuplicate = std::adjacent_find(ordered.cbegin(), ordered.cend(),
                                                             [](const ClipPropertiesDto &left,
                                                                const ClipPropertiesDto &right) {
                                                                 return left.id == right.id;
                                                             }) != ordered.cend();
                if (hasDuplicate) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("properties"), QStringLiteral("Clip IDs must be unique")));
                }

                QList<ClipPropertyEdit> edits;
                QList<ObjectRef> affected;
                edits.reserve(ordered.size());
                affected.reserve(ordered.size());
                bool changed = false;
                bool geometryChanged = false;
                RevisionScope written;
                for (const auto &entry : ordered) {
                    if (!validClipProperties(entry)) {
                        return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                            QStringLiteral("properties"),
                            QStringLiteral("Clip geometry or gain is invalid")));
                    }
                    auto resolved = m_objects.clip(session, entry.id);
                    if (!resolved)
                        return AutomationResult<MutationResult>(resolved.getError());
                    auto *clip = resolved.get().clip;
                    auto *track = resolved.get().track;
                    const Clip::ClipCommonProperties previous(*clip);
                    if (!clipPropertiesEqual(previous, entry)) {
                        changed = true;
                        const auto fields = changedClipFields(previous, entry);
                        geometryChanged |= fields.isEmpty();
                        written.append(fields);
                    }
                    affected.append({ObjectKind::Clip, entry.id.value()});
                    edits.append({previous, toModelProperties(entry), clip, track, track});
                }

                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed || edits.isEmpty())
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));

                auto actions = std::make_unique<ClipActions>();
                actions->editClips(edits);
                return m_committer.commit(session, std::move(actions), affected, {},
                                          geometryChanged ? RevisionScope{} : written);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::patchClipProperties(const CommandContext &context,
                                                     const ClipPropertiesPatchDto &patch) {
        return patchClipProperties(OperationIds::clips::set_properties, context, patch);
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::renameClip(const CommandContext &context, const ClipId clipId,
                                            const QString &name) {
        return patchClipProperties(OperationIds::clips::rename, context,
                                   {.id = clipId, .name = name});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setClipGain(const CommandContext &context, const ClipId clipId,
                                             const double gain) {
        return patchClipProperties(OperationIds::clips::set_gain, context,
                                   {.id = clipId, .gain = gain});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::setClipMute(const CommandContext &context, const ClipId clipId,
                                             const bool mute) {
        return patchClipProperties(OperationIds::clips::set_mute, context,
                                   {.id = clipId, .mute = mute});
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::patchClipProperties(const OperationId &operationId,
                                                     const CommandContext &context,
                                                     const ClipPropertiesPatchDto &patch) {
        const auto fields = clipFields(patch);
        return m_dispatcher.dispatchDocumentCommand(
            operationId, context,
            [this, patch](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.clip(session, patch.id);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = resolved.get().clip;
                const Clip::ClipCommonProperties previous(*clip);
                auto next = previous;
                if (patch.name)
                    next.name = *patch.name;
                if (patch.start)
                    next.start = *patch.start;
                if (patch.length)
                    next.length = *patch.length;
                if (patch.clipStart)
                    next.clipStart = *patch.clipStart;
                if (patch.clipLen)
                    next.clipLen = *patch.clipLen;
                if (patch.gain)
                    next.gain = *patch.gain;
                if (patch.mute)
                    next.mute = *patch.mute;
                const ClipPropertiesDto validated{patch.id,
                                                  next.name,
                                                  next.start,
                                                  next.length,
                                                  next.clipStart,
                                                  next.clipLen,
                                                  next.gain,
                                                  next.mute,
                                                  next.trimStartMs,
                                                  next.playLengthMs,
                                                  next.materialLengthMs};
                if (!validClipProperties(validated)) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("properties"),
                        QStringLiteral("Clip geometry or gain is invalid")));
                }
                auto *targetTrack = resolved.get().track;
                if (patch.targetTrackId) {
                    auto target = m_objects.track(session, *patch.targetTrackId);
                    if (!target)
                        return AutomationResult<MutationResult>(target.getError());
                    targetTrack = target.get();
                }
                const bool trackChanged = targetTrack != resolved.get().track;
                const bool changed = trackChanged || !clipPropertiesEqual(previous, validated);
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Clip, patch.id.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<ClipActions>();
                if (trackChanged) {
                    actions->moveClipToTrack(previous, next, clip, resolved.get().track,
                                             targetTrack);
                } else if (clip->clipType() == Clip::Audio) {
                    actions->editAudioClipProperties({previous}, {next},
                                                     {static_cast<AudioClip *>(clip)},
                                                     {resolved.get().track});
                } else {
                    actions->editSingingClipProperties({previous}, {next},
                                                       {static_cast<SingingClip *>(clip)},
                                                       {resolved.get().track});
                }
                const auto written =
                    trackChanged ? RevisionScope{} : changedClipFields(previous, validated);
                return m_committer.commit(session, std::move(actions), affected, {}, written);
            },
            fields);
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::relocateAudioClip(
        const CommandContext &context, const ClipId clipId, const QString &path,
        const AudioPathInfo &pathInfo, const QJsonObject &formatData) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::audio_clips::relocate, context,
            [this, clipId, path, pathInfo, formatData](DocumentSession &session,
                                                       const bool validateOnly) {
                auto resolved = m_objects.audioClip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                if (path.isEmpty()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("path"), QStringLiteral("Audio path is empty")));
                }
                auto *clip = static_cast<AudioClip *>(resolved.get().clip);
                auto effectivePathInfo = pathInfo;
                if (effectivePathInfo.relativeDir.isEmpty()) {
                    effectivePathInfo.relativeDir =
                        DiffscopeAudioWorkspace::relativeDirFor(path, session.path());
                }
                const bool changed =
                    clip->path() != path ||
                    clip->pathInfo().relativeDir != effectivePathInfo.relativeDir ||
                    clip->pathInfo().sha512 != effectivePathInfo.sha512 ||
                    clip->workspace().value(kAudioFormatDataKey) != formatData ||
                    clip->pathStatus() != AudioClip::PathStatus::Normal;
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Clip, clipId.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<ClipActions>();
                actions->relocateAudioClip(clip, path, effectivePathInfo, formatData);
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult>
        ProjectAutomationFacade::confirmAudioClipPath(const CommandContext &context,
                                                      const ClipId clipId) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::audio_clips::confirm_path, context,
            [this, clipId](DocumentSession &session, const bool validateOnly) {
                auto resolved = m_objects.audioClip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = static_cast<AudioClip *>(resolved.get().clip);
                const bool changed = clip->pathStatus() != AudioClip::PathStatus::Normal;
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Clip, clipId.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                return AutomationResult<MutationResult>(m_committer.commitStateChange(
                    session, changed,
                    [clip] { clip->setPathStatus(AudioClip::PathStatus::Normal); }, affected));
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::confirmAudioClipPath(
        const CommandContext &context, const ClipId clipId, const QString &path,
        const AudioPathInfo &pathInfo, const QJsonObject &formatData) {
        return m_dispatcher.dispatchDocumentCommand(
            OperationIds::audio_clips::confirm_path, context,
            [this, clipId, path, pathInfo, formatData](DocumentSession &session,
                                                       const bool validateOnly) {
                auto resolved = m_objects.audioClip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                if (path.isEmpty()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("path"), QStringLiteral("Audio path is empty")));
                }
                auto *clip = static_cast<AudioClip *>(resolved.get().clip);
                auto effectivePathInfo = pathInfo;
                if (effectivePathInfo.relativeDir.isEmpty()) {
                    effectivePathInfo.relativeDir =
                        DiffscopeAudioWorkspace::relativeDirFor(path, session.path());
                }
                const bool changed =
                    clip->path() != path ||
                    clip->pathInfo().relativeDir != effectivePathInfo.relativeDir ||
                    clip->pathInfo().sha512 != effectivePathInfo.sha512 ||
                    clip->workspace().value(kAudioFormatDataKey) != formatData ||
                    clip->pathStatus() != AudioClip::PathStatus::Normal;
                const auto affected = QList<ObjectRef>{
                    {ObjectKind::Clip, clipId.value()}
                };
                if (validateOnly)
                    return AutomationResult<MutationResult>(
                        m_committer.preview(session, changed, affected));
                if (!changed)
                    return AutomationResult<MutationResult>(m_committer.unchanged(session));
                auto actions = std::make_unique<ClipActions>();
                actions->relocateAudioClip(clip, path, effectivePathInfo, formatData);
                return m_committer.commit(session, std::move(actions), affected);
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::applyAudioDecodeCache(
        const CommandContext &context, const ClipId clipId,
        const AudioAssetSnapshotDto &expectedAsset, const AudioInfoModel &audioInfo) {
        return m_dispatcher.dispatchDocumentCommandWithoutRevisionCheck(
            OperationIds::audio_clips::apply_decode_cache, context,
            [this, clipId, expectedAsset, audioInfo](DocumentSession &session,
                                                     const bool validateOnly) {
                auto resolved = m_objects.audioClip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = static_cast<AudioClip *>(resolved.get().clip);
                if (!decodeSourceMatches(*clip, expectedAsset))
                    return AutomationResult<MutationResult>(staleAudioAsset(clipId));
                const bool cacheChanged = !audioInfoEqual(clip->audioInfo(), audioInfo);
                const bool statusChanged = clip->pathStatus() == AudioClip::PathStatus::Missing;
                const bool changed = cacheChanged || statusChanged;
                if (!validateOnly && changed) {
                    if (cacheChanged) {
                        clip->setAudioInfo(audioInfo);
                        clip->notifyPropertyChanged();
                    }
                    if (statusChanged)
                        clip->setPathStatus(AudioClip::PathStatus::Normal);
                }
                return AutomationResult<MutationResult>(
                    cacheMutationResult(session, changed, validateOnly));
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::setAudioClipPathStatus(
        const CommandContext &context, const ClipId clipId,
        const AudioAssetSnapshotDto &expectedAsset, const AudioClip::PathStatus status) {
        return m_dispatcher.dispatchDocumentCommandWithoutRevisionCheck(
            OperationIds::audio_clips::set_path_status, context,
            [this, clipId, expectedAsset, status](DocumentSession &session,
                                                  const bool validateOnly) {
                auto resolved = m_objects.audioClip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = static_cast<AudioClip *>(resolved.get().clip);
                if (clip->sourceGeneration() != expectedAsset.sourceGeneration ||
                    clip->path() != expectedAsset.path)
                    return AutomationResult<MutationResult>(staleAudioAsset(clipId));
                const bool changed = clip->pathStatus() != status;
                if (!validateOnly && changed)
                    clip->setPathStatus(status);
                return AutomationResult<MutationResult>(
                    cacheMutationResult(session, changed, validateOnly));
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::applyResolvedAudioPath(
        const CommandContext &context, const ClipId clipId,
        const AudioAssetSnapshotDto &expectedAsset, const QString &resolvedPath,
        const AudioClip::PathStatus status) {
        return m_dispatcher.dispatchDocumentCommandWithoutRevisionCheck(
            OperationIds::audio_clips::apply_resolved_path, context,
            [this, clipId, expectedAsset, resolvedPath, status](DocumentSession &session,
                                                                const bool validateOnly) {
                auto resolved = m_objects.audioClip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = static_cast<AudioClip *>(resolved.get().clip);
                if (!resolveSourceMatches(*clip, expectedAsset))
                    return AutomationResult<MutationResult>(staleAudioAsset(clipId));
                const QFileInfo resolvedFile(resolvedPath);
                if (!resolvedFile.isAbsolute()) {
                    return AutomationResult<MutationResult>(invalidResolvedAudioPath(
                        clipId, QStringLiteral("Resolved audio path must be absolute")));
                }
                if (!resolvedFile.exists()) {
                    AutomationError error;
                    error.code = AutomationErrorCode::FileNotFound;
                    error.message = QStringLiteral("Resolved audio file does not exist");
                    error.fieldPath = QStringLiteral("resolved_path");
                    error.object = ObjectRef{ObjectKind::Clip, clipId.value()};
                    return AutomationResult<MutationResult>(std::move(error));
                }
                if (!resolvedFile.isFile()) {
                    return AutomationResult<MutationResult>(invalidResolvedAudioPath(
                        clipId, QStringLiteral("Resolved audio path is not a file")));
                }
                const bool changed = clip->path() != resolvedPath || clip->pathStatus() != status;
                if (!validateOnly && changed) {
                    const bool pathChanged = clip->path() != resolvedPath;
                    clip->setPathStatus(status);
                    clip->setPath(resolvedPath);
                    if (!pathChanged)
                        clip->notifySourceChanged();
                }
                return AutomationResult<MutationResult>(
                    cacheMutationResult(session, changed, validateOnly));
            });
    }

    AutomationResult<MutationResult> ProjectAutomationFacade::setAudioClipHash(
        const CommandContext &context, const ClipId clipId,
        const AudioAssetSnapshotDto &expectedAsset, const QString &sha512) {
        return m_dispatcher.dispatchDocumentCommandWithoutRevisionCheck(
            OperationIds::audio_clips::set_hash, context,
            [this, clipId, expectedAsset, sha512](DocumentSession &session,
                                                  const bool validateOnly) {
                auto resolved = m_objects.audioClip(session, clipId);
                if (!resolved)
                    return AutomationResult<MutationResult>(resolved.getError());
                auto *clip = static_cast<AudioClip *>(resolved.get().clip);
                if (clip->sourceGeneration() != expectedAsset.sourceGeneration ||
                    clip->path() != expectedAsset.path)
                    return AutomationResult<MutationResult>(staleAudioAsset(clipId));
                if (sha512.isEmpty()) {
                    return AutomationResult<MutationResult>(AutomationError::invalidArgument(
                        QStringLiteral("sha512"), QStringLiteral("Audio hash is empty")));
                }
                const bool changed = clip->pathInfo().sha512 != sha512;
                if (!validateOnly && changed) {
                    auto info = clip->pathInfo();
                    info.sha512 = sha512;
                    clip->setPathInfo(info);
                }
                return AutomationResult<MutationResult>(
                    cacheMutationResult(session, changed, validateOnly));
            });
    }

} // namespace Automation
