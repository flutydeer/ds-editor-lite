#include "ClipsInfo.h"
#include "ParameterCurvesJson.h"

#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/SpeakerMixData.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/Support/VersionUtils.h>

#include <limits>

namespace {

    QJsonObject serializeSingerInfo(const SingerInfo &singerInfo) {
        if (singerInfo.isEmpty())
            return {};

        QJsonObject obj;
        QJsonObject identifierObj;
        const auto identifier = singerInfo.identifier();
        if (!identifier.singerId.isEmpty())
            identifierObj["singerId"] = identifier.singerId;
        if (!identifier.packageId.isEmpty())
            identifierObj["packageId"] = identifier.packageId;
        if (!identifier.packageVersion.isNull())
            identifierObj["packageVersion"] = identifier.packageVersion.toString();
        if (!identifierObj.isEmpty())
            obj["identifier"] = identifierObj;
        if (!singerInfo.name().isEmpty())
            obj["name"] = singerInfo.name();
        if (!singerInfo.defaultLanguage().isEmpty())
            obj["defaultLanguage"] = singerInfo.defaultLanguage();
        return obj;
    }

    SingerInfo deserializeSingerInfo(const QJsonObject &obj) {
        if (obj.isEmpty())
            return {};

        const auto identifierObj = obj["identifier"].toObject();
        SingerIdentifier identifier;
        identifier.singerId = identifierObj["singerId"].toString();
        identifier.packageId = identifierObj["packageId"].toString();
        identifier.packageVersion = VersionUtils::parse(identifierObj["packageVersion"].toString());
        if (identifier.isEmpty())
            return {};

        const auto resolved = packageManager->findSingerByIdentifier(identifier);
        if (!resolved.isEmpty())
            return resolved;

        return SingerInfo(identifier, obj["name"].toString(), {}, {},
                          obj["defaultLanguage"].toString(), {});
    }

    QJsonObject serializeSpeakerInfo(const SpeakerInfo &speakerInfo) {
        if (speakerInfo.isEmpty())
            return {};

        QJsonObject obj;
        if (!speakerInfo.id().isEmpty())
            obj["id"] = speakerInfo.id();
        if (!speakerInfo.name().isEmpty())
            obj["name"] = speakerInfo.name();
        if (!speakerInfo.toneMin().isEmpty())
            obj["toneMin"] = speakerInfo.toneMin();
        if (!speakerInfo.toneMax().isEmpty())
            obj["toneMax"] = speakerInfo.toneMax();
        return obj;
    }

    SpeakerInfo deserializeSpeakerInfo(const QJsonObject &obj) {
        if (obj.isEmpty())
            return {};

        const auto id = obj["id"].toString();
        if (id.isEmpty())
            return {};

        return SpeakerInfo(id, obj["name"].toString(), obj["toneMin"].toString(),
                           obj["toneMax"].toString());
    }

    SpeakerInfo resolveSpeakerInfo(const SingerInfo &singerInfo, const SpeakerInfo &fallback) {
        if (fallback.isEmpty())
            return {};

        for (const auto &speaker : singerInfo.speakers()) {
            if (speaker.id() == fallback.id())
                return speaker;
        }
        return fallback;
    }

    QJsonArray encodeWeights(const QVector<double> &weights) {
        QJsonArray array;
        for (const double weight : weights)
            array.append(weight);
        return array;
    }

    QVector<double> decodeWeights(const QJsonArray &array) {
        QVector<double> weights;
        weights.reserve(array.size());
        for (const auto &value : array)
            weights.append(value.toDouble());
        return weights;
    }

    QJsonObject serializeSpeakerMixData(const SpeakerMixModel::SpeakerMixData &data) {
        const auto normalized = SpeakerMixModel::normalizeSpeakerMixData(data);
        if (normalized.mode == SpeakerMixModel::SingerSourceMode::Single)
            return {};

        QJsonObject obj;
        obj["mode"] =
            normalized.mode == SpeakerMixModel::SingerSourceMode::FixedMix ? "fixed" : "dynamic";
        obj["dynamicBypassed"] = normalized.dynamicBypassed;

        QJsonArray sources;
        for (const auto &source : normalized.sources)
            sources.append(serializeSpeakerInfo(source.speaker));
        obj["sources"] = sources;
        if (!normalized.fixedWeights.isEmpty())
            obj["fixedWeights"] = encodeWeights(normalized.fixedWeights);
        if (!normalized.sourcePresetId.isEmpty()) {
            QJsonObject presetObj;
            presetObj["id"] = normalized.sourcePresetId;
            presetObj["name"] = normalized.sourcePresetName;
            presetObj["dirty"] = normalized.sourcePresetDirty;
            obj["sourcePreset"] = presetObj;
        }
        if (!normalized.dynamicKeyframes.isEmpty()) {
            QJsonArray keyframes;
            for (const auto &keyframe : normalized.dynamicKeyframes) {
                QJsonObject keyframeObj;
                keyframeObj["tick"] = keyframe.tick;
                keyframeObj["weights"] = encodeWeights(keyframe.weights);
                keyframes.append(keyframeObj);
            }
            obj["dynamicKeyframes"] = keyframes;
        }
        return obj;
    }

    SpeakerMixModel::SpeakerMixData deserializeSpeakerMixData(const QJsonObject &obj,
                                                              const SingerInfo &singerInfo) {
        if (obj.isEmpty())
            return {};

        SpeakerMixModel::SpeakerMixData data;
        const auto mode = obj["mode"].toString();
        if (mode == "fixed")
            data.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
        else if (mode == "dynamic")
            data.mode = SpeakerMixModel::SingerSourceMode::DynamicMix;
        else
            return {};
        data.dynamicBypassed = obj["dynamicBypassed"].toBool();

        for (const auto &sourceValue : obj["sources"].toArray()) {
            const auto speaker =
                resolveSpeakerInfo(singerInfo, deserializeSpeakerInfo(sourceValue.toObject()));
            if (!speaker.isEmpty())
                data.sources.append({speaker});
        }
        data.fixedWeights = decodeWeights(obj["fixedWeights"].toArray());
        const auto presetObj = obj["sourcePreset"].toObject();
        data.sourcePresetId = presetObj["id"].toString();
        data.sourcePresetName = presetObj["name"].toString();
        data.sourcePresetDirty = presetObj["dirty"].toBool();
        for (const auto &keyframeValue : obj["dynamicKeyframes"].toArray()) {
            const auto keyframeObj = keyframeValue.toObject();
            SpeakerMixModel::SpeakerMixKeyframe keyframe;
            keyframe.tick = keyframeObj["tick"].toInt();
            keyframe.weights = decodeWeights(keyframeObj["weights"].toArray());
            data.dynamicKeyframes.append(keyframe);
        }
        return SpeakerMixModel::normalizeSpeakerMixData(data);
    }

}

static QJsonObject serializeClipCommon(const Clip *clip) {
    QJsonObject obj;
    obj["name"] = clip->name();
    obj["start"] = clip->start();
    obj["length"] = clip->length();
    obj["clipStart"] = clip->clipStart();
    obj["clipLen"] = clip->clipLen();
    obj["gain"] = clip->gain();
    obj["mute"] = clip->mute();

    QJsonObject ws;
    const auto workspace = clip->workspace();
    for (auto it = workspace.begin(); it != workspace.end(); ++it)
        ws[it.key()] = it.value();
    obj["workspace"] = ws;

    return obj;
}

static void deserializeClipCommon(Clip *clip, const QJsonObject &obj) {
    clip->setName(obj["name"].toString());
    clip->setStart(obj["start"].toInt());
    clip->setLength(obj["length"].toInt());
    clip->setClipStart(obj["clipStart"].toInt());
    clip->setClipLen(obj["clipLen"].toInt());
    clip->setGain(obj["gain"].toDouble());
    clip->setMute(obj["mute"].toBool());

    const auto ws = obj["workspace"].toObject();
    for (auto it = ws.begin(); it != ws.end(); ++it)
        clip->workspace()[it.key()] = it.value().toObject();
}

QJsonObject ClipsInfo::serializeToJson(const ClipsInfo &info) {
    QJsonArray clipList;
    for (const auto clip : info.clips) {
        QJsonObject obj = serializeClipCommon(clip);

        if (clip->clipType() == IClip::Singing) {
            const auto singingClip = static_cast<SingingClip *>(clip);
            obj["type"] = "singing";
            const bool useTrackInfo = singingClip->usesTrackVoiceContext();
            obj["useTrackSingerInfo"] = useTrackInfo;
            // An unresolved source route is unknown, not an authoritative empty
            // route, so only a known route is recorded.
            const auto sourceSupport =
                LanguageCompatibility::conversionSupport(singingClip->singerInfo());
            obj["sourceFallbackLanguage"] =
                sourceSupport.isKnown() ? singingClip->fallbackLanguage() : QString();
            obj["sourceFallbackRecorded"] = sourceSupport.isKnown();
            obj["singer"] = serializeSingerInfo(singingClip->singerInfo());
            obj["speaker"] = serializeSpeakerInfo(singingClip->speakerInfo());
            obj["speakerMix"] = serializeSpeakerMixData(singingClip->speakerMixData());

            QJsonArray notesArr;
            const auto notes = singingClip->notes().toList();
            for (const auto note : notes)
                notesArr.append(note->serialize());
            obj["notes"] = notesArr;
            obj["parameters"] = ClipboardDataModel::serializeParameters(
                Automation::clipDraftDto(*singingClip).params);

        } else if (clip->clipType() == IClip::Audio) {
            const auto audioClip = static_cast<AudioClip *>(clip);
            obj["type"] = "audio";
            obj["path"] = audioClip->path();
            obj["relativeDir"] = audioClip->pathInfo().relativeDir;
            obj["sha512"] = audioClip->pathInfo().sha512;
            if (!audioClip->referenceDirectory().isEmpty())
                obj["referenceDirectory"] = audioClip->referenceDirectory();
            // Realtime truth so paste after a tempo edit stays time-accurate
            if (audioClip->hasRealTimeAnchor()) {
                obj["trimStartMs"] = audioClip->trimStartMs();
                obj["playLengthMs"] = audioClip->playLengthMs();
                obj["materialLengthMs"] = audioClip->materialLengthMs();
            }
        }

        clipList.append(obj);
    }

    QJsonArray offsetsArr;
    for (const auto offset : info.trackIndexOffsets)
        offsetsArr.append(offset);

    QJsonObject root;
    if (!info.sourceDocument.isNull())
        root["sourceDocument"] = info.sourceDocument.toString();
    root["clips"] = clipList;
    root["trackIndexOffsets"] = offsetsArr;
    return root;
}

ClipsInfo ClipsInfo::deserializeFromJson(const QJsonObject &root) {
    ClipsInfo info;
    info.sourceDocument = Automation::DocumentId::fromString(root["sourceDocument"].toString());

    const auto clipList = root["clips"].toArray();
    for (const auto &val : clipList) {
        const auto obj = val.toObject();
        const auto type = obj["type"].toString();

        Clip *clip = nullptr;
        if (type == "singing") {
            auto singingClip = new SingingClip;

            const auto notesArr = obj["notes"].toArray();
            for (const auto &noteVal : notesArr) {
                auto note = new Note;
                note->deserialize(noteVal.toObject());
                singingClip->insertNote(note);
            }
            for (const auto &parameter :
                 ClipboardDataModel::deserializeParameters(obj["parameters"].toArray())) {
                auto *param = singingClip->params.getParamByName(parameter.name);
                if (!param)
                    continue;
                QList<Curve *> curves;
                for (const auto &curve : parameter.curves)
                    curves.append(Automation::buildCurve(curve).release());
                param->setCurves(parameter.type, curves, singingClip);
            }
            const bool useTrackInfo = obj["useTrackSingerInfo"].toBool(true);
            const auto singer = deserializeSingerInfo(obj["singer"].toObject());
            const auto speaker =
                resolveSpeakerInfo(singer, deserializeSpeakerInfo(obj["speaker"].toObject()));
            const auto mix = deserializeSpeakerMixData(obj["speakerMix"].toObject(), singer);
            if (useTrackInfo)
                singingClip->setTrackVoiceContext(singer, speaker, mix);
            else
                singingClip->setOwnVoiceContext(singer, speaker, mix);
            clip = singingClip;

        } else if (type == "audio") {
            auto audioClip = new AudioClip;
            audioClip->setPath(obj["path"].toString());
            audioClip->setPathInfo({obj["relativeDir"].toString(), obj["sha512"].toString()});
            audioClip->setReferenceDirectory(obj["referenceDirectory"].toString());
            clip = audioClip;
        }

        if (clip) {
            deserializeClipCommon(clip, obj);
            info.sourceFallbackLanguages.append(obj["sourceFallbackLanguage"].toString());
            info.sourceFallbackKnown.append(obj["sourceFallbackRecorded"].toBool());
            if (type == "audio" && obj.contains("playLengthMs")) {
                static_cast<AudioClip *>(clip)->setRealTimeAnchor(
                    obj["trimStartMs"].toDouble(), obj["playLengthMs"].toDouble(),
                    obj["materialLengthMs"].toDouble());
            }
            info.clips.append(clip);
        }
    }

    const auto offsetsArr = root["trackIndexOffsets"].toArray();
    for (const auto &val : offsetsArr)
        info.trackIndexOffsets.append(val.toInt());

    return info;
}

QList<Automation::ClipInsertDto>
    ClipsInfo::preparePaste(const QList<Track *> &tracks, int tick, int trackIndex,
                            Automation::DocumentId targetDocument) const {
    if (clips.isEmpty() || trackIndex < 0 || trackIndex >= tracks.size())
        return {};

    int minStart = clips.first()->start();
    for (const auto *clip : clips)
        minStart = qMin(minStart, clip->start());
    const auto offset = static_cast<qint64>(tick) - minStart;

    QList<Automation::ClipInsertDto> inserts;
    for (qsizetype i = 0; i < clips.size(); ++i) {
        const auto *clip = clips.at(i);
        if (!clip)
            continue;
        const auto targetIndex = static_cast<int>(qBound<qint64>(
            0, static_cast<qint64>(trackIndex) + trackIndexOffsets.value(i, 0), tracks.size() - 1));
        auto draft = Automation::clipDraftDto(*clip);
        if (draft.usesTrackVoiceContext && clip->clipType() == IClip::Singing &&
            !sourceDocument.isNull() && !targetDocument.isNull() &&
            sourceDocument != targetDocument) {
            const auto *singing = static_cast<const SingingClip *>(clip);
            draft.usesTrackVoiceContext = false;
            draft.ownSingerInfo = singing->singerInfo();
            draft.ownSpeakerInfo = singing->speakerInfo();
            draft.ownSpeakerMixData = singing->speakerMixData();
        }
        // The detached clipboard clip has no voice context, so the derived value
        // is not a source state. Only a payload that recorded the route may
        // drive the cascade, otherwise an older payload would look like a clip
        // copied from a singer without any conversion route.
        draft.hasSourceFallbackLanguage = false;
        draft.sourceFallbackLanguage.clear();
        if (sourceFallbackKnown.value(i)) {
            draft.hasSourceFallbackLanguage = true;
            draft.sourceFallbackLanguage = sourceFallbackLanguages.value(i);
        }
        const auto translatedStart = static_cast<qint64>(draft.properties.start) + offset;
        if (translatedStart < std::numeric_limits<int>::min() ||
            translatedStart > std::numeric_limits<int>::max()) {
            return {};
        }
        draft.properties.start = static_cast<int>(translatedStart);
        inserts.append({Automation::TrackId(tracks.at(targetIndex)->id()), std::move(draft)});
    }
    return inserts;
}
