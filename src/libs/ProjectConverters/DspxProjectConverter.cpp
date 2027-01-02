#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectConverters/DspxProjectParser.h>
#include <lite/ProjectConverters/DspxPhonemeCompat.h>

#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>

#include <opendspx/model.h>
#include <opendspx/singlesinger.h>
#include <opendspx/mixedsinger.h>
#include <opendspx/serializer/serializer.h>

#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/Params.h>
#include <lite/ProjectModel/AppModel/Curve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/SpeakerMixData.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/Utils/DiffscopeAudioWorkspace.h>

#include <QDebug>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QSaveFile>
#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <functional>

namespace stdc {

    using JsonValue = json::Value;
    using JsonArray = json::Array;
    using JsonObject = json::Object;

}

namespace {

    using namespace SpeakerMixModel;
    using SingerResolver = std::function<SingerInfo(const SingerIdentifier &)>;

    class JsonStdc {
    public:
        static stdc::JsonValue fromQJsonValue(const QJsonValue &v) {
            if (v.isString())
                return v.toString().toStdString();

            if (v.isBool())
                return v.toBool();

            if (v.isDouble())
                return v.toDouble();

            if (v.isArray()) {
                stdc::JsonArray ret;
                std::ranges::transform(v.toArray(), std::back_inserter(ret),
                                       &JsonStdc::fromQJsonValue);
                return ret;
            }

            if (v.isObject()) {
                stdc::JsonObject ret;
                for (auto [key, value] : v.toObject().asKeyValueRange()) {
                    ret[key.toString().toStdString()] = fromQJsonValue(value);
                }
                return ret;
            }

            return {};
        }

        static QJsonValue toQJsonValue(const stdc::JsonValue &v) {
            if (v.isString())
                return QString::fromStdString(v.toString());

            if (v.isBool())
                return v.toBool();

            // An integer and a double are separate types here, but QJsonValue keeps only one
            if (v.isNumber())
                return v.toDouble();

            if (v.isArray()) {
                QJsonArray ret;
                std::ranges::transform(v.toArray(), std::back_inserter(ret),
                                       &JsonStdc::toQJsonValue);
                return ret;
            }

            if (v.isObject()) {
                QJsonObject ret;
                for (const auto &[key, value] : v.toObject()) {
                    ret[QString::fromStdString(key)] = toQJsonValue(value);
                }
                return ret;
            }

            return {};
        }
    };

    // ========== DS Editor Lite workspace helpers ==========

    constexpr const char *kDsWorkspaceKey = "ds-editor-lite";
    constexpr int kDsWorkspaceSchemaVersion = 1;

    // Read the "ds-editor-lite" key from an opendspx Workspace as QJsonObject
    QJsonObject dsWorkspaceFrom(const opendspx::Workspace &workspace) {
        auto it = workspace.find(kDsWorkspaceKey);
        if (it == workspace.end())
            return {};
        return JsonStdc::toQJsonValue(it->second).toObject();
    }

    // Write a QJsonObject into the "ds-editor-lite" key of an opendspx Workspace, preserving other
    // keys
    void writeDsWorkspace(opendspx::Workspace &workspace, const QJsonObject &obj) {
        if (obj.isEmpty())
            return;
        workspace[kDsWorkspaceKey] = JsonStdc::fromQJsonValue(obj).toObject();
    }

    // ---- Identifier helpers ----

    QJsonObject encodeSingerIdentifier(const SingerIdentifier &identifier, bool includeSingerId) {
        QJsonObject obj;
        if (includeSingerId && !identifier.singerId.isEmpty())
            obj["singerId"] = identifier.singerId;
        if (!identifier.packageId.isEmpty())
            obj["packageId"] = identifier.packageId;
        if (!identifier.packageVersion.isNull())
            obj["packageVersion"] = identifier.packageVersion.toString();
        return obj;
    }

    SingerIdentifier decodeSingerIdentifier(const QJsonObject &obj,
                                            const QString &officialSingerId = {}) {
        SingerIdentifier id;
        id.singerId = officialSingerId.isEmpty() ? obj["singerId"].toString() : officialSingerId;
        id.packageId = obj["packageId"].toString();
        id.packageVersion = QVersionNumber::fromString(obj["packageVersion"].toString());
        return id;
    }

    // ---- SingerInfo helpers ----

    QJsonObject encodeSingerInfoForWorkspace(const SingerInfo &singerInfo, bool includeSingerId) {
        if (singerInfo.isEmpty())
            return {};
        QJsonObject obj;
        obj["schemaVersion"] = kDsWorkspaceSchemaVersion;
        auto identifierObj = encodeSingerIdentifier(singerInfo.identifier(), includeSingerId);
        if (!identifierObj.isEmpty())
            obj["identifier"] = identifierObj;
        if (!singerInfo.name().isEmpty())
            obj["name"] = singerInfo.name();
        if (!singerInfo.defaultLanguage().isEmpty())
            obj["defaultLanguage"] = singerInfo.defaultLanguage();
        return obj;
    }

    SingerInfo decodeSingerInfoFromWorkspace(const QJsonObject &obj,
                                             const SingerResolver &resolveSinger,
                                             const QString &officialSingerId = {}) {
        if (obj.isEmpty() && officialSingerId.isEmpty())
            return {};

        auto identifierObj = obj["identifier"].toObject();
        auto identifier = decodeSingerIdentifier(identifierObj, officialSingerId);

        if (identifier.isEmpty())
            return {};

        // Try to resolve from package manager
        auto resolved = resolveSinger(identifier);
        if (!resolved.isEmpty())
            return resolved;

        // Construct fallback SingerInfo (标记 Pending，PackageManager 未就绪)
        auto name = obj["name"].toString();
        auto defaultLanguage = obj["defaultLanguage"].toString();
        SingerInfo fallback(identifier, name, {}, {}, defaultLanguage, {});
        fallback.setResolutionState(ResolutionState::Pending);
        return fallback;
    }

    // ---- SpeakerInfo helpers ----

    QJsonObject encodeSpeakerInfoForWorkspace(const SpeakerInfo &speakerInfo) {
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

    SpeakerInfo decodeSpeakerInfoFromWorkspace(const QJsonObject &obj) {
        if (obj.isEmpty())
            return {};
        auto id = obj["id"].toString();
        auto name = obj["name"].toString();
        auto toneMin = obj["toneMin"].toString();
        auto toneMax = obj["toneMax"].toString();
        if (id.isEmpty())
            return {};
        return SpeakerInfo(id, name, toneMin, toneMax);
    }

    SpeakerInfo resolveSpeakerInfo(const SingerInfo &singerInfo, const SpeakerInfo &fallback) {
        if (fallback.isEmpty())
            return {};
        // Try to find the speaker by id in the singer's speaker list
        for (const auto &speaker : singerInfo.speakers()) {
            if (speaker.id() == fallback.id())
                return speaker;
        }
        return fallback;
    }

    SpeakerInfo resolveSpeakerInfoStrict(const SingerInfo &singerInfo,
                                         const SpeakerInfo &fallback) {
        if (fallback.isEmpty())
            return {};
        // An unavailable package cannot invalidate the sources stored in the project.
        if (singerInfo.resolutionState() != ResolutionState::Resolved)
            return fallback;
        for (const auto &speaker : singerInfo.speakers()) {
            if (speaker.id() == fallback.id())
                return speaker;
        }
        return {};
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

    QJsonObject encodeSpeakerMixDataForWorkspace(const SpeakerMixData &data) {
        const auto normalized = normalizeSpeakerMixData(data);
        if (normalized.mode == SingerSourceMode::Single)
            return {};

        QJsonObject obj;
        obj["mode"] = normalized.mode == SingerSourceMode::FixedMix ? "fixed" : "dynamic";
        obj["dynamicBypassed"] = normalized.dynamicBypassed;

        QJsonArray sources;
        for (const auto &source : normalized.sources)
            sources.append(encodeSpeakerInfoForWorkspace(source.speaker));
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
                keyframeObj["id"] = keyframe.id;
                keyframeObj["tick"] = keyframe.tick;
                keyframeObj["weights"] = encodeWeights(keyframe.weights);
                keyframes.append(keyframeObj);
            }
            obj["dynamicKeyframes"] = keyframes;
        }
        return obj;
    }

    SpeakerMixData decodeSpeakerMixDataFromWorkspace(const QJsonObject &obj,
                                                     const SingerInfo &effectiveSinger) {
        if (obj.isEmpty())
            return {};

        const auto modeText = obj["mode"].toString();
        SpeakerMixData data;
        if (modeText == "fixed") {
            data.mode = SingerSourceMode::FixedMix;
        } else if (modeText == "dynamic") {
            data.mode = SingerSourceMode::DynamicMix;
        } else {
            return {};
        }
        data.dynamicBypassed = obj["dynamicBypassed"].toBool();

        const auto sourcesArray = obj["sources"].toArray();
        if (sourcesArray.size() < 2)
            return {};

        // 预解析原始 sources 与原始 weights，按 spk 过滤后保留可用 sources 并相应地
        // 重建 weights 长度（N-1 explicit → M-1 explicit）。
        // 否则 normalizeSpeakerMixData 会判 InvalidFixedWeights/InvalidDynamicKeyframes
        // 整体退化为 Single，旧项目文件的混合配置被静默丢弃。
        //
        // 过滤规则（按优先级）:
        //   1. resolveSpeakerInfoStrict: spk.id 必须在 effectiveSinger.speakers()
        //   2. 若 effectiveSinger.capability().mixableSpeakers 非空: spk.id 必须 ∈ 该集合
        struct RawSource {
            SpeakerInfo speaker;
            bool valid = false;
        };

        QList<RawSource> rawSources;
        rawSources.reserve(sourcesArray.size());
        for (const auto &sourceValue : sourcesArray) {
            const auto fallback = decodeSpeakerInfoFromWorkspace(sourceValue.toObject());
            if (fallback.isEmpty()) {
                rawSources.append({{}, false});
                continue;
            }
            const auto resolved = resolveSpeakerInfoStrict(effectiveSinger, fallback);
            if (resolved.isEmpty()) {
                rawSources.append({fallback, false}); // 记录原始名用于 dropped 列表
                continue;
            }
            // 额外校验: 若 capability.mixableSpeakers 非空, spk.id 必须 ∈ 该集合
            const auto &cap = effectiveSinger.capability();
            if (cap && !cap->mixableSpeakers.isEmpty() &&
                !cap->mixableSpeakers.contains(resolved.id())) {
                rawSources.append({resolved, false});
                continue;
            }
            rawSources.append({resolved, true});
        }

        QStringList dropped;
        for (const auto &r : rawSources) {
            if (!r.valid && !r.speaker.isEmpty())
                dropped.append(r.speaker.id());
        }
        if (!dropped.isEmpty()) {
            qWarning().noquote() << "[DspxProjectConverter] Singer" << effectiveSinger.singerId()
                                 << "dropped legacy speakers:" << dropped.join(", ");
        }

        // 仅保留 valid sources
        QList<int> validIndices;
        for (int i = 0; i < rawSources.size(); ++i) {
            if (rawSources[i].valid)
                validIndices.append(i);
        }
        if (validIndices.size() < 2) {
            // 退化为 Single (兼容旧行为)
            return {};
        }

        for (int idx : validIndices)
            data.sources.append({rawSources[idx].speaker});

        // 重建 weights: original explicit (N-1) → full (N) → filter (M) → explicit (M-1)
        const auto originalCount = rawSources.size();
        const auto remapWeights = [&validIndices,
                                   originalCount](const QVector<double> &explicitWeights) {
            // explicit weights size 应为 originalCount - 1
            if (explicitWeights.size() != originalCount - 1)
                return QVector<double>();
            const auto full = fullWeightsFromExplicitWeights(explicitWeights);
            if (full.size() != originalCount)
                return QVector<double>();
            QVector<double> filtered;
            filtered.reserve(validIndices.size());
            for (int idx : validIndices)
                filtered.append(full.value(idx));
            return explicitWeightsFromFullWeights(filtered);
        };

        if (obj.contains("fixedWeights"))
            data.fixedWeights = remapWeights(decodeWeights(obj["fixedWeights"].toArray()));

        const auto presetObj = obj["sourcePreset"].toObject();
        data.sourcePresetId = presetObj["id"].toString();
        data.sourcePresetName = presetObj["name"].toString();
        data.sourcePresetDirty = presetObj["dirty"].toBool();

        const auto keyframesArray = obj["dynamicKeyframes"].toArray();
        if (!keyframesArray.isEmpty()) {
            for (const auto &keyframeValue : keyframesArray) {
                const auto keyframeObj = keyframeValue.toObject();
                SpeakerMixKeyframe keyframe;
                if (const auto id = keyframeObj["id"].toInt(-1); id >= 0)
                    keyframe.id = id;
                keyframe.tick = keyframeObj["tick"].toInt();
                const auto remapped = remapWeights(decodeWeights(keyframeObj["weights"].toArray()));
                // 若 weights 长度不匹配则跳过该 keyframe（normalize 会处理空 keyframes）
                if (!remapped.isEmpty()) {
                    keyframe.weights = remapped;
                    data.dynamicKeyframes.append(keyframe);
                }
            }
        }

        return normalizeSpeakerMixData(data);
    }

    // ---- opendspx Singer helpers ----

    constexpr const char *kDiffSingerCategory = "diffscope-synth:diffsinger";

    struct DecodedSingerSource {
        SingerInfo singerInfo;
        SpeakerInfo speakerInfo;
        SpeakerMixData speakerMixData;
        bool hasSinger = false;
    };

    struct WeightedSingerSource {
        SingerInfo singerInfo;
        SpeakerInfo speakerInfo;
        double weight = 1.0;
    };

    struct SpeakerWeight {
        SpeakerInfo speaker;
        double weight = 0.0;
    };

    QString encodeDspxSingerId(const SingerIdentifier &identifier) {
        if (identifier.packageId.isEmpty() || identifier.packageVersion.isNull() ||
            identifier.singerId.isEmpty())
            return {};
        return QString("%1@%2[%3]")
            .arg(identifier.packageId, identifier.packageVersion.toString(), identifier.singerId);
    }

    SingerIdentifier decodeDspxSingerId(const QString &idText) {
        const auto atIndex = idText.indexOf('@');
        const auto leftBracketIndex = idText.indexOf('[', atIndex + 1);
        const auto rightBracketIndex = idText.lastIndexOf(']');
        if (atIndex <= 0 || leftBracketIndex <= atIndex + 1 ||
            rightBracketIndex != idText.size() - 1 || rightBracketIndex <= leftBracketIndex + 1)
            return {};

        SingerIdentifier identifier;
        identifier.packageId = idText.left(atIndex);
        identifier.packageVersion =
            QVersionNumber::fromString(idText.mid(atIndex + 1, leftBracketIndex - atIndex - 1));
        identifier.singerId =
            idText.mid(leftBracketIndex + 1, rightBracketIndex - leftBracketIndex - 1);
        if (identifier.packageId.isEmpty() || identifier.packageVersion.isNull() ||
            identifier.singerId.isEmpty())
            return {};
        return identifier;
    }

    SingerInfo resolveSingerInfo(const SingerIdentifier &identifier, const QJsonObject &fallback,
                                 const SingerResolver &resolveSinger) {
        if (identifier.isEmpty())
            return {};

        auto resolved = resolveSinger(identifier);
        if (!resolved.isEmpty())
            return resolved;

        SingerInfo fallbackInfo(identifier, fallback["singerName"].toString(), {}, {},
                                fallback["defaultLanguage"].toString(), {});
        fallbackInfo.setResolutionState(ResolutionState::Pending);
        return fallbackInfo;
    }

    QJsonObject encodeSingerSourceWorkspace(const SingerInfo &singerInfo,
                                            const SpeakerInfo &speakerInfo) {
        QJsonObject obj;
        obj["schemaVersion"] = kDsWorkspaceSchemaVersion;
        if (!singerInfo.name().isEmpty())
            obj["singerName"] = singerInfo.name();
        if (!singerInfo.defaultLanguage().isEmpty())
            obj["defaultLanguage"] = singerInfo.defaultLanguage();

        auto speakerObj = encodeSpeakerInfoForWorkspace(speakerInfo);
        if (!speakerObj.isEmpty())
            obj["speaker"] = speakerObj;
        return obj;
    }

    QJsonObject encodeSingerExtra(const SpeakerInfo &speakerInfo) {
        QJsonObject obj;
        obj["speaker"] = speakerInfo.id();
        return obj;
    }

    opendspx::SingerRef encodeSingleSingerRef(const SingerInfo &singerInfo,
                                              const SpeakerInfo &speakerInfo) {
        auto singer = std::make_shared<opendspx::SingleSinger>();
        singer->id = encodeDspxSingerId(singerInfo.identifier()).toStdString();
        singer->extra = JsonStdc::fromQJsonValue(encodeSingerExtra(speakerInfo));
        writeDsWorkspace(singer->workspace, encodeSingerSourceWorkspace(singerInfo, speakerInfo));
        return singer;
    }

    opendspx::SourceMixingRatio encodeSourceMixingRatio(const QVector<double> &weights) {
        opendspx::SourceMixingRatio ratio;
        ratio.reserve(static_cast<size_t>(weights.size()));
        for (const auto weight : weights)
            ratio.push_back(weight);
        return ratio;
    }

    QVector<double> fullWeightsFromSourceRatio(const opendspx::SourceMixingRatio &ratio,
                                               const int sourceCount) {
        if (sourceCount <= 0)
            return {};

        QVector<double> weights;
        weights.reserve(sourceCount);
        double sum = 0.0;
        for (int i = 0; i < sourceCount - 1; ++i) {
            const auto weight = i < static_cast<int>(ratio.size()) ? ratio[i] : 0.0;
            weights.append(weight);
            sum += weight;
        }
        weights.append(1.0 - sum);
        return weights;
    }

    QVector<double> unitWeights(const int sourceCount) {
        QVector<double> weights;
        weights.resize(sourceCount);
        std::fill(weights.begin(), weights.end(), 1.0);
        return weights;
    }

    QJsonObject encodeSourceMixStateForWorkspace(const SpeakerMixData &data) {
        const auto normalized = normalizeSpeakerMixData(data);
        QJsonObject obj;

        if (normalized.mode == SingerSourceMode::DynamicMix) {
            obj["dynamicBypassed"] = normalized.dynamicBypassed;
            if (!normalized.fixedWeights.isEmpty())
                obj["fixedWeights"] = encodeWeights(normalized.fixedWeights);
        }

        if (!normalized.sourcePresetId.isEmpty()) {
            QJsonObject presetObj;
            presetObj["id"] = normalized.sourcePresetId;
            presetObj["name"] = normalized.sourcePresetName;
            presetObj["dirty"] = normalized.sourcePresetDirty;
            obj["sourcePreset"] = presetObj;
        }

        return obj;
    }

    void applySourceMixStateFromWorkspace(SpeakerMixData &data, const QJsonObject &obj) {
        if (obj.isEmpty())
            return;

        if (data.mode == SingerSourceMode::DynamicMix) {
            data.dynamicBypassed = obj["dynamicBypassed"].toBool();
            if (obj.contains("fixedWeights"))
                data.fixedWeights = decodeWeights(obj["fixedWeights"].toArray());
        }

        const auto presetObj = obj["sourcePreset"].toObject();
        data.sourcePresetId = presetObj["id"].toString();
        data.sourcePresetName = presetObj["name"].toString();
        data.sourcePresetDirty = presetObj["dirty"].toBool();
        data = normalizeSpeakerMixData(data);
    }

    std::optional<WeightedSingerSource>
        decodeSingleSingerSource(const std::shared_ptr<opendspx::SingleSinger> &single,
                                 const double weight, const SingerResolver &resolveSinger) {
        const auto identifier = decodeDspxSingerId(QString::fromStdString(single->id));
        if (identifier.isEmpty())
            return std::nullopt;

        const auto sourceDsWs = dsWorkspaceFrom(single->workspace);
        const auto singerInfo = resolveSingerInfo(identifier, sourceDsWs, resolveSinger);
        if (singerInfo.isEmpty())
            return std::nullopt;

        const auto extra = JsonStdc::toQJsonValue(single->extra).toObject();
        QString speakerId;
        if (extra.contains("speaker")) {
            speakerId = extra["speaker"].toString();
        } else {
            speakerId = sourceDsWs["speaker"].toObject()["id"].toString();
        }

        SpeakerInfo speakerInfo;
        if (!speakerId.isEmpty()) {
            const auto workspaceSpeaker =
                decodeSpeakerInfoFromWorkspace(sourceDsWs["speaker"].toObject());
            const auto fallbackSpeaker =
                workspaceSpeaker.id() == speakerId ? workspaceSpeaker : SpeakerInfo(speakerId);
            speakerInfo = resolveSpeakerInfo(singerInfo, fallbackSpeaker);
        }

        return WeightedSingerSource{singerInfo, speakerInfo, weight};
    }

    QVector<WeightedSingerSource> flattenSingerSource(const opendspx::SingerRef &singerRef,
                                                      const double weight,
                                                      const SingerResolver &resolveSinger) {
        QVector<WeightedSingerSource> result;
        if (!singerRef)
            return result;

        if (singerRef->type == opendspx::Singer::Type::Single) {
            auto single = std::static_pointer_cast<opendspx::SingleSinger>(singerRef);
            const auto source = decodeSingleSingerSource(single, weight, resolveSinger);
            if (source.has_value())
                result.append(*source);
            return result;
        }

        auto mixed = std::static_pointer_cast<opendspx::MixedSinger>(singerRef);
        const auto weights =
            fullWeightsFromSourceRatio(mixed->ratio, static_cast<int>(mixed->singers.size()));
        for (int i = 0; i < static_cast<int>(mixed->singers.size()); ++i)
            result.append(
                flattenSingerSource(mixed->singers[i], weight * weights.value(i), resolveSinger));
        return result;
    }

    QVector<WeightedSingerSource>
        flattenSingerSources(const std::vector<opendspx::SingerRef> &singers,
                             const QVector<double> &weights, const SingerResolver &resolveSinger) {
        QVector<WeightedSingerSource> result;
        for (int i = 0; i < static_cast<int>(singers.size()); ++i)
            result.append(flattenSingerSource(singers[i], weights.value(i), resolveSinger));
        return result;
    }

    QVector<SpeakerWeight> mergeSpeakerWeights(const QVector<WeightedSingerSource> &sources,
                                               const SingerIdentifier &identifier) {
        QVector<SpeakerWeight> result;
        for (const auto &source : sources) {
            if (source.singerInfo.identifier() != identifier)
                continue;

            const auto speakerId = source.speakerInfo.id();
            auto it = std::find_if(result.begin(), result.end(), [&](const auto &item) {
                return item.speaker.id() == speakerId;
            });
            if (it == result.end()) {
                result.append({source.speakerInfo, source.weight});
            } else {
                it->weight += source.weight;
            }
        }
        return result;
    }

    bool canUseSpeakerMixSources(const QVector<SpeakerWeight> &speakerWeights) {
        if (speakerWeights.size() < 2)
            return false;
        return std::ranges::none_of(speakerWeights,
                                    [](const auto &source) { return source.speaker.isEmpty(); });
    }

    SpeakerMixData fixedSpeakerMixFromWeights(const QVector<SpeakerWeight> &speakerWeights,
                                              const QJsonObject &sourceMixState) {
        SpeakerMixData data;
        if (!canUseSpeakerMixSources(speakerWeights))
            return data;

        data.mode = SingerSourceMode::FixedMix;
        QVector<double> fullWeights;
        fullWeights.reserve(speakerWeights.size());
        for (const auto &source : speakerWeights) {
            data.sources.append({source.speaker});
            fullWeights.append(source.weight);
        }
        data.fixedWeights = explicitWeightsFromFullWeights(fullWeights);
        applySourceMixStateFromWorkspace(data, sourceMixState);
        return normalizeSpeakerMixData(data);
    }

    DecodedSingerSource
        decodedSingleSourceFromFlattened(const QVector<WeightedSingerSource> &flattenedSources) {
        DecodedSingerSource result;
        if (flattenedSources.isEmpty())
            return result;

        result.singerInfo = flattenedSources.first().singerInfo;
        result.speakerInfo = flattenedSources.first().speakerInfo;
        result.hasSinger = true;
        return result;
    }

    DecodedSingerSource decodeFixedSingerSources(const opendspx::Sources &sources,
                                                 const QJsonObject &sourceMixState,
                                                 const SingerResolver &resolveSinger) {
        const auto flattenedSources =
            flattenSingerSource(sources.singers.front(), 1.0, resolveSinger);
        auto result = decodedSingleSourceFromFlattened(flattenedSources);
        if (!result.hasSinger)
            return result;

        const auto speakerWeights =
            mergeSpeakerWeights(flattenedSources, result.singerInfo.identifier());
        result.speakerMixData = fixedSpeakerMixFromWeights(speakerWeights, sourceMixState);
        return result;
    }

    DecodedSingerSource decodeDynamicSingerSources(const opendspx::Sources &sources,
                                                   const QJsonObject &sourceMixState,
                                                   const SingerResolver &resolveSinger) {
        const auto sourceOrder = flattenSingerSources(
            sources.singers, unitWeights(static_cast<int>(sources.singers.size())), resolveSinger);
        auto result = decodedSingleSourceFromFlattened(sourceOrder);
        if (!result.hasSinger)
            return result;

        const auto identifier = result.singerInfo.identifier();
        const auto speakerWeights = mergeSpeakerWeights(sourceOrder, identifier);
        if (!canUseSpeakerMixSources(speakerWeights))
            return result;

        SpeakerMixData data;
        data.mode = SingerSourceMode::DynamicMix;
        for (const auto &source : speakerWeights)
            data.sources.append({source.speaker});

        for (const auto &anchor : sources.mix) {
            const auto topLevelWeights =
                fullWeightsFromSourceRatio(anchor.ratio, static_cast<int>(sources.singers.size()));
            const auto flattenedAnchorSources =
                flattenSingerSources(sources.singers, topLevelWeights, resolveSinger);
            const auto mergedWeights = mergeSpeakerWeights(flattenedAnchorSources, identifier);

            QVector<double> fullWeights;
            fullWeights.reserve(speakerWeights.size());
            for (const auto &source : speakerWeights) {
                auto it =
                    std::find_if(mergedWeights.begin(), mergedWeights.end(), [&](const auto &item) {
                        return item.speaker.id() == source.speaker.id();
                    });
                fullWeights.append(it == mergedWeights.end() ? 0.0 : it->weight);
            }

            SpeakerMixKeyframe keyframe;
            keyframe.tick = anchor.pos;
            keyframe.weights = explicitWeightsFromFullWeights(fullWeights);
            data.dynamicKeyframes.append(keyframe);
        }

        applySourceMixStateFromWorkspace(data, sourceMixState);
        result.speakerMixData = normalizeSpeakerMixData(data);
        return result;
    }

    DecodedSingerSource decodeDspxSingerSources(const opendspx::Sources &sources,
                                                const QJsonObject &sourceMixState,
                                                const SingerResolver &resolveSinger) {
        if (sources.category != kDiffSingerCategory || sources.singers.empty())
            return {};

        if (!sources.mix.empty())
            return decodeDynamicSingerSources(sources, sourceMixState, resolveSinger);

        if (sources.singers.size() == 1 &&
            sources.singers.front()->type == opendspx::Singer::Type::Mixed)
            return decodeFixedSingerSources(sources, sourceMixState, resolveSinger);

        const auto flattenedSources =
            flattenSingerSource(sources.singers.front(), 1.0, resolveSinger);
        return decodedSingleSourceFromFlattened(flattenedSources);
    }

    std::optional<opendspx::Sources> encodeDspxSingerSources(const SingerInfo &singerInfo,
                                                             const SpeakerInfo &speakerInfo,
                                                             const SpeakerMixData &mixData) {
        if (encodeDspxSingerId(singerInfo.identifier()).isEmpty())
            return std::nullopt;

        opendspx::Sources sources;
        sources.category = kDiffSingerCategory;
        const auto normalizedMix = normalizeSpeakerMixData(mixData);

        if (normalizedMix.mode == SingerSourceMode::FixedMix) {
            auto mixed = std::make_shared<opendspx::MixedSinger>();
            mixed->ratio = encodeSourceMixingRatio(normalizedMix.fixedWeights);
            for (const auto &source : normalizedMix.sources)
                mixed->singers.push_back(encodeSingleSingerRef(singerInfo, source.speaker));
            sources.singers.push_back(mixed);
            return sources;
        }

        if (normalizedMix.mode == SingerSourceMode::DynamicMix) {
            for (const auto &source : normalizedMix.sources)
                sources.singers.push_back(encodeSingleSingerRef(singerInfo, source.speaker));
            for (const auto &keyframe : normalizedMix.dynamicKeyframes) {
                opendspx::DynamicMixingAnchor anchor;
                anchor.pos = keyframe.tick;
                anchor.ratio = encodeSourceMixingRatio(keyframe.weights);
                sources.mix.push_back(anchor);
            }
            return sources;
        }

        sources.singers.push_back(encodeSingleSingerRef(singerInfo, speakerInfo));
        return sources;
    }
}

DspxProjectConverter::DspxProjectConverter(DspxParamConversionOptions paramOptions)
    : m_paramOptions(paramOptions) {
}

SingerInfo DspxProjectConverter::resolveSinger(const SingerIdentifier &identifier) const {
    return packageManager->findSingerByIdentifier(identifier);
}

bool DspxProjectConverter::loadParsedProject(const opendspx::Model &dspxModel, AppModel *model,
                                             LoopSettings &loopSettings, QString &errMsg,
                                             ImportMode mode) {
    Q_UNUSED(mode);
    const auto paramSemantics = dspxParamLoadSemantics(dspxModel, m_paramOptions);
    const SingerResolver singerResolver = [this](const SingerIdentifier &identifier) {
        return resolveSinger(identifier);
    };
    auto decodeCurves = [&](const std::vector<opendspx::ParamCurveRef> &dspxCurveRefs,
                            const ParamInfo::Name name) {
        QVector<Curve *> curves;
        for (const opendspx::ParamCurveRef &dspxCurveRef : dspxCurveRefs) {
            if (dspxCurveRef->type == opendspx::ParamCurve::Type::Free) {
                const auto castCurveRef =
                    std::static_pointer_cast<opendspx::ParamCurveFree>(dspxCurveRef);
                const auto curve = new DrawCurve;
                curve->setLocalStart(castCurveRef->start);
                curve->step = castCurveRef->step;
                QList<int> values;
                values.reserve(static_cast<qsizetype>(castCurveRef->values.size()));
                for (const int value : castCurveRef->values)
                    values.append(dspxParamValueFromFile(value, name, paramSemantics));
                curve->setValues(values);
                curves.append(curve);
            } else if (dspxCurveRef->type == opendspx::ParamCurve::Type::Anchor) {
                const auto castCurveRef =
                    std::static_pointer_cast<opendspx::ParamCurveAnchor>(dspxCurveRef);
                const auto curve = new AnchorCurve;
                curve->setLocalStart(castCurveRef->start);
                for (const auto &dspxNode : castCurveRef->nodes) {
                    const auto node = new AnchorNode(
                        dspxNode.x,
                        dspxParamValueFromFile(dspxNode.y, name, paramSemantics));
                    node->setInterpMode(AnchorNode::None);
                    if (dspxNode.interp == opendspx::AnchorNode::Interpolation::Linear) {
                        node->setInterpMode(AnchorNode::Linear);
                    } else if (dspxNode.interp == opendspx::AnchorNode::Interpolation::Hermite) {
                        node->setInterpMode(AnchorNode::Hermite);
                    } /*else if (dspxNode.interp == opendspx::AnchorPoint::Interpolation::Cubic) {
                        node->setInterpMode(DsAnchorNode::Cubic);
                    }*/
                    curve->insertNode(node);
                }
                curves.append(curve);
            }
        }
        return curves;
    };

    auto decodeSingingParam = [&](const opendspx::Param &dspxParam, SingingClip *clip,
                                  const ParamInfo::Name name) {
        Param param;
        param.setCurves(Param::Original, decodeCurves(dspxParam.original, name), clip);
        param.setCurves(Param::Edited, decodeCurves(dspxParam.edited, name), clip);
        param.setCurves(Param::Envelope, decodeCurves(dspxParam.transform, name), clip);
        return param;
    };

    auto decodeSingingParams = [&](const opendspx::Params &dspxParams, SingingClip *clip) {
        ParamInfo params(clip);
        const bool standardKeys = paramSemantics == DspxParamSemantics::Standard;
        const opendspx::Param emptyParam;
        const auto paramAt = [&](const char *key,
                                 const char *fallback) -> const opendspx::Param & {
            auto it = dspxParams.find(key);
            if (it == dspxParams.end() && fallback)
                it = dspxParams.find(fallback);
            return it == dspxParams.end() ? emptyParam : it->second;
        };
        const auto decode = [&](const char *key, const char *fallback,
                                const ParamInfo::Name name) {
            return decodeSingingParam(paramAt(key, fallback), clip, name);
        };
        params.pitch = decode("pitch", nullptr, ParamInfo::Pitch);
        params.expressiveness = decode("expressiveness", nullptr, ParamInfo::Expressiveness);
        params.energy = decode("energy", nullptr, ParamInfo::Energy);
        params.breathiness = decode("breathiness", nullptr, ParamInfo::Breathiness);
        params.voicing = decode("voicing", nullptr, ParamInfo::Voicing);
        params.tension = decode("tension", nullptr, ParamInfo::Tension);
        params.mouthOpening = decode(standardKeys ? "mouth_opening" : "mouthOpening",
                                     standardKeys ? "mouthOpening" : "mouth_opening",
                                     ParamInfo::MouthOpening);
        params.gender = decode("gender", nullptr, ParamInfo::Gender);
        params.velocity = decode("velocity", nullptr, ParamInfo::Velocity);
        params.toneShift = decode(standardKeys ? "tone_shift" : "toneShift",
                                  standardKeys ? "toneShift" : "tone_shift",
                                  ParamInfo::ToneShift);
        return params;
    };

    auto decodeNotes = [&](const std::vector<opendspx::Note> &dspxNotes) {
        QList<Note *> notes;
        for (const opendspx::Note &dspxNote : dspxNotes) {
            const auto note = new Note;
            note->setLocalStart(dspxNote.pos);
            note->setLength(dspxNote.length);
            note->setKeyIndex(dspxNote.keyNum);
            note->setCentShift(dspxNote.centShift);
            note->setLyric(QString::fromStdString(dspxNote.lyric));
            note->setLanguage(QString::fromStdString(dspxNote.language));
            note->setPronunciation(
                Pronunciation(QString::fromStdString(dspxNote.pronunciation.original),
                              QString::fromStdString(dspxNote.pronunciation.edited)));
            QMap<QString, QJsonObject> workspace;
            for (const auto &[key, value] : dspxNote.workspace) {
                workspace[QString::fromStdString(key)] = JsonStdc::toQJsonValue(value).toObject();
            }
            note->setWorkspace(workspace);
            const auto dsWorkspace = dsWorkspaceFrom(dspxNote.workspace);
            const auto phonemeValue = dsWorkspace.value("phoneme");
            const auto workspacePhoneme = phonemeValue.toObject();
            note->setPhonemes(DspxPhonemeCompat::decode(
                dspxNote.phonemes, phonemeValue.isObject() ? &workspacePhoneme : nullptr));
            notes.append(note);
        }
        return notes;
    };
    auto decodeClips = [&](const std::vector<opendspx::ClipRef> &dspxClips, Track *track) {
        for (const auto &dspxClip : dspxClips) {
            if (dspxClip->type == opendspx::Clip::Type::Singing) {
                const auto castClip = std::static_pointer_cast<opendspx::SingingClip>(dspxClip);
                const auto clip = new SingingClip;
                clip->setName(QString::fromStdString(castClip->name));
                auto start = castClip->time.pos - castClip->time.clipStart;
                clip->setStart(start);
                clip->setClipStart(castClip->time.clipStart);
                clip->setLength(castClip->time.length);
                clip->setClipLen(castClip->time.clipLen);
                clip->setGain(castClip->control.gain);
                clip->setMute(castClip->control.mute);
                auto notes = decodeNotes(castClip->notes);
                for (const auto &note : notes)
                    clip->insertNote(note);
                clip->params = std::move(decodeSingingParams(castClip->params, clip));
                QMap<QString, QJsonObject> workspace;
                for (const auto &[key, value] : castClip->workspace) {
                    workspace[QString::fromStdString(key)] =
                        JsonStdc::toQJsonValue(value).toObject();
                }
                clip->workspace() = workspace;

                // Inject track voice context for inheritance
                clip->setTrackVoiceContext(track->singerInfo(), track->speakerInfo(),
                                           track->speakerMixData());

                // Read official sources for clip singer/speaker/mix
                DecodedSingerSource officialSource;
                auto clipDsWs = dsWorkspaceFrom(castClip->workspace);
                if (castClip->sources.has_value()) {
                    officialSource = decodeDspxSingerSources(
                        *castClip->sources, clipDsWs["sourceMixState"].toObject(), singerResolver);
                }

                // Read DS workspace for clip flags/language

                // Determine useTrackSingerInfo
                bool useTrackSingerInfo = true;
                if (clipDsWs.contains("useTrackSingerInfo")) {
                    useTrackSingerInfo = clipDsWs["useTrackSingerInfo"].toBool();
                } else if (officialSource.hasSinger) {
                    // Third-party file with official singer but no DS workspace flag
                    useTrackSingerInfo = false;
                }

                if (useTrackSingerInfo) {
                    clip->useTrackSingerAndSpeaker();
                } else if (officialSource.hasSinger) {
                    clip->setOwnVoiceContext(officialSource.singerInfo, officialSource.speakerInfo,
                                             officialSource.speakerMixData);
                } else {
                    qWarning() << "DspxProjectConverter: clip requests own singer info but has no "
                                  "supported DiffSinger sources:"
                               << QString::fromStdString(castClip->name);
                    clip->setOwnVoiceContext({}, {}, {});
                }

                track->insertClip(clip);
            } else if (dspxClip->type == opendspx::Clip::Type::Audio) {
                const auto castClip = std::static_pointer_cast<opendspx::AudioClip>(dspxClip);
                const auto clip = new AudioClip;
                clip->setName(QString::fromStdString(castClip->name));
                auto start = castClip->time.pos - castClip->time.clipStart;
                clip->setStart(start);
                clip->setClipStart(castClip->time.clipStart);
                clip->setLength(castClip->time.length);
                clip->setClipLen(castClip->time.clipLen);
                clip->setGain(castClip->control.gain);
                clip->setMute(castClip->control.mute);
                clip->setPath(QString::fromStdString(castClip->path));
                QMap<QString, QJsonObject> workspace;
                for (const auto &[key, value] : castClip->workspace) {
                    workspace[QString::fromStdString(key)] =
                        JsonStdc::toQJsonValue(value).toObject();
                }
                clip->workspace() = workspace;
                clip->setPathInfo(DiffscopeAudioWorkspace::read(workspace));
                track->insertClip(clip);
            }
        }
    };

    auto decodeTracks = [&](const std::vector<opendspx::Track> &dspxTracks, AppModel *model_) {
        int i = 0;
        for (const auto &dspxTrack : dspxTracks) {
            const auto track = new Track;
            auto trackControl = TrackControl();
            trackControl.setGain(dspxTrack.control.gain);
            trackControl.setPan(dspxTrack.control.pan);
            trackControl.setMute(dspxTrack.control.mute);
            trackControl.setSolo(dspxTrack.control.solo);
            track->setName(QString::fromStdString(dspxTrack.name));
            track->setControl(trackControl);

            // Read track singer/speaker from DS workspace
            auto trackDsWs = dsWorkspaceFrom(dspxTrack.workspace);
            if (!trackDsWs.isEmpty()) {
                auto singerObj = trackDsWs["singer"].toObject();
                auto singerInfo = decodeSingerInfoFromWorkspace(singerObj, singerResolver);
                auto speakerObj = trackDsWs["speaker"].toObject();
                auto speakerInfo =
                    resolveSpeakerInfo(singerInfo, decodeSpeakerInfoFromWorkspace(speakerObj));
                if (!singerInfo.isEmpty() || !speakerInfo.isEmpty())
                    track->setSingerAndSpeakerInfo(singerInfo, speakerInfo);

                if (trackDsWs.contains("colorIndex"))
                    track->setColorIndex(trackDsWs["colorIndex"].toInt());

                track->setSpeakerMixData(decodeSpeakerMixDataFromWorkspace(
                    trackDsWs["speakerMix"].toObject(), track->singerInfo()));
            }

            decodeClips(dspxTrack.clips, track);
            model_->insertTrack(track, i);
            i++;
        }
    };

    const auto &timeline = dspxModel.content.timeline;
    if (timeline.timeSignatures.empty() || timeline.tempos.empty()) {
        errMsg = QCoreApplication::translate(
            "DspxProjectConverter", "Failed to load project file: timeline is incomplete.");
        return false;
    }

    QList<Tempo> tempos;
    tempos.reserve(static_cast<qsizetype>(timeline.tempos.size()));
    for (const auto &tempo : timeline.tempos) {
        if (tempo.value <= 0 || tempo.pos < 0) {
            errMsg = QCoreApplication::translate(
                "DspxProjectConverter",
                "Failed to load project file: timeline values are invalid.");
            return false;
        }
        tempos.append({tempo.pos, tempo.value});
    }
    QList<TimeSignature> timeSignatures;
    timeSignatures.reserve(static_cast<qsizetype>(timeline.timeSignatures.size()));
    for (const auto &signature : timeline.timeSignatures) {
        if (signature.numerator <= 0 || signature.denominator <= 0 || signature.index < 0) {
            errMsg = QCoreApplication::translate(
                "DspxProjectConverter",
                "Failed to load project file: timeline values are invalid.");
            return false;
        }
        // opendspx::TimeSignature::index is the measure number the signature
        // takes effect at; it maps directly onto TimeSignature::barIndex.
        timeSignatures.append(
            TimeSignature(signature.index, signature.numerator, signature.denominator));
    }
    if (!Timeline::isTimeSignatureProjectionValid(timeSignatures)) {
        errMsg = QCoreApplication::translate(
            "DspxProjectConverter", "Failed to load project file: timeline values are invalid.");
        return false;
    }
    model->setTimeline(Timeline(std::move(tempos), std::move(timeSignatures)));
    auto masterControl = TrackControl();
    masterControl.setGain(dspxModel.content.master.control.gain);
    masterControl.setPan(dspxModel.content.master.control.pan);
    masterControl.setMute(dspxModel.content.master.control.mute);
    model->setMasterControl(masterControl);
    decodeTracks(dspxModel.content.tracks, model);

    const auto &workspace = dspxModel.content.workspace;
    if (workspace.contains("loop"))
        loopSettings.deserialize(JsonStdc::toQJsonValue(workspace.at("loop")).toObject());
    else
        loopSettings = LoopSettings();

    return true;
}

bool DspxProjectConverter::load(const QString &path, AppModel *model, QString &errMsg,
                                ImportMode mode) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        errMsg =
            QCoreApplication::translate("DspxProjectConverter", "Failed to open project file: %1")
                .arg(path);
        return false;
    }

    auto parseResult = DspxProjectParser::parse(file.readAll());
    if (!parseResult.success()) {
        errMsg = QCoreApplication::translate("DspxProjectConverter",
                                             "Failed to load project file.\npath: %1\n%2")
                     .arg(path, parseResult.errorMessage);
        return false;
    }

    LoopSettings loopSettings;
    if (!loadParsedProject(*parseResult.model, model, loopSettings, errMsg, mode))
        return false;
    applyLoadedLoopSettings(loopSettings);
    return true;
}

opendspx::Model DspxProjectConverter::encodeProject(const QString &path,
                                                    const AppModel *model) const {

    const auto paramSemantics = m_paramOptions.semantics;
    auto encodeCurves = [&](const QList<Curve *> &dsCurves,
                            std::vector<opendspx::ParamCurveRef> &curves,
                            const ParamInfo::Name name) {
        for (const auto &dsCurve : dsCurves) {
            if (dsCurve->type() == Curve::CurveType::Draw) {
                const auto castCurve = dynamic_cast<DrawCurve *>(dsCurve);
                const auto curve = std::make_shared<opendspx::ParamCurveFree>();
                curve->start = castCurve->localStart();
                curve->step = castCurve->step;
                for (const auto v : castCurve->values()) {
                    curve->values.push_back(dspxParamValueToFile(v, name, paramSemantics));
                }
                curves.push_back(curve);
            } else if (dsCurve->type() == Curve::CurveType::Anchor) {
                const auto castCurve = dynamic_cast<AnchorCurve *>(dsCurve);
                const auto curve = std::make_shared<opendspx::ParamCurveAnchor>();
                curve->start = dsCurve->localStart();
                for (const auto dsNode : castCurve->nodes()) {
                    opendspx::AnchorNode node;
                    node.x = dsNode->pos();
                    node.y =
                        dspxParamValueToFile(dsNode->value(), name, paramSemantics);
                    if (dsNode->interpMode() == AnchorNode::None) {
                        node.interp = opendspx::AnchorNode::Interpolation::None;
                    } else if (dsNode->interpMode() == AnchorNode::Linear) {
                        node.interp = opendspx::AnchorNode::Interpolation::Linear;
                    } else if (dsNode->interpMode() == AnchorNode::Hermite) {
                        node.interp = opendspx::AnchorNode::Interpolation::Hermite;
                    } /*else if (dsNode->interpMode() == DsAnchorNode::Cubic) {
                        node.interp = opendspx::AnchorNode::Interpolation::Cubic;
                    }*/
                    curve->nodes.push_back(node);
                }
                curves.push_back(curve);
            }
        }
    };

    auto encodeSingingParam = [&](const Param &dsParam, opendspx::Param &param,
                                  const ParamInfo::Name name) {
        encodeCurves(dsParam.curves(Param::Original), param.original, name);
        encodeCurves(dsParam.curves(Param::Edited), param.edited, name);
        encodeCurves(dsParam.curves(Param::Envelope), param.transform, name);
    };

    auto encodeSingingParams = [&](const ParamInfo &dsParams, opendspx::Params &params) {
        const bool standardKeys = paramSemantics != DspxParamSemantics::Compatible;
        encodeSingingParam(dsParams.pitch, params["pitch"], ParamInfo::Pitch);
        encodeSingingParam(dsParams.expressiveness, params["expressiveness"],
                           ParamInfo::Expressiveness);
        encodeSingingParam(dsParams.energy, params["energy"], ParamInfo::Energy);
        encodeSingingParam(dsParams.breathiness, params["breathiness"],
                           ParamInfo::Breathiness);
        encodeSingingParam(dsParams.voicing, params["voicing"], ParamInfo::Voicing);
        encodeSingingParam(dsParams.tension, params["tension"], ParamInfo::Tension);
        encodeSingingParam(dsParams.mouthOpening,
                           params[standardKeys ? "mouth_opening" : "mouthOpening"],
                           ParamInfo::MouthOpening);
        encodeSingingParam(dsParams.gender, params["gender"], ParamInfo::Gender);
        encodeSingingParam(dsParams.velocity, params["velocity"], ParamInfo::Velocity);
        encodeSingingParam(dsParams.toneShift,
                           params[standardKeys ? "tone_shift" : "toneShift"],
                           ParamInfo::ToneShift);
    };



    auto encodeNotes = [&](const OverlappableSerialList<Note> &dsNotes,
                           std::vector<opendspx::Note> &notes) {
        for (const auto dsNote : dsNotes) {
            opendspx::Note note;
            note.pos = dsNote->localStart();
            note.length = dsNote->length();
            note.keyNum = dsNote->keyIndex();
            note.centShift = dsNote->centShift();
            note.lyric = dsNote->lyric().toStdString();
            note.language = dsNote->language().toStdString();
            note.pronunciation.original = dsNote->pronunciation().original.toStdString();
            note.pronunciation.edited = dsNote->pronunciation().edited.toStdString();
            auto workspace = dsNote->workspace();
            auto dsWorkspace = workspace.value(kDsWorkspaceKey);
            auto workspacePhoneme = dsWorkspace.value("phoneme").toObject();
            DspxPhonemeCompat::encode(dsNote->phonemes(), note.phonemes, workspacePhoneme);
            dsWorkspace["phoneme"] = workspacePhoneme;
            workspace[kDsWorkspaceKey] = dsWorkspace;
            for (const auto &[key, value] : workspace.asKeyValueRange()) {
                note.workspace[key.toStdString()] = JsonStdc::fromQJsonValue(value).toObject();
            }
            notes.push_back(note);
        }
    };

    auto encodeClips = [&](const Track *dsTrack, opendspx::Track &track) {
        for (const auto clip : dsTrack->clips()) {
            if (clip->clipType() == Clip::Singing) {
                const auto singingClip = dynamic_cast<SingingClip *>(clip);
                auto singClip = std::make_shared<opendspx::SingingClip>();
                singClip->name = clip->name().toStdString();
                singClip->time.pos = clip->start() + clip->clipStart();
                singClip->time.clipStart = clip->clipStart();
                singClip->time.length = clip->length();
                singClip->time.clipLen = clip->clipLen();
                singClip->control.gain = clip->gain();
                singClip->control.mute = clip->mute();

                // Preserve existing workspace keys
                for (const auto &[key, value] : clip->workspace().asKeyValueRange()) {
                    singClip->workspace[key.toStdString()] =
                        JsonStdc::fromQJsonValue(value).toObject();
                }

                // Write clip DS workspace (flags/speaker/input language)
                QJsonObject clipDsWs;
                clipDsWs["schemaVersion"] = kDsWorkspaceSchemaVersion;
                const bool useTrackInfo = singingClip->usesTrackVoiceContext();
                clipDsWs["useTrackSingerInfo"] = useTrackInfo;

                if (!useTrackInfo) {
                    auto sourceMixState =
                        encodeSourceMixStateForWorkspace(singingClip->ownSpeakerMixData());
                    if (!sourceMixState.isEmpty())
                        clipDsWs["sourceMixState"] = sourceMixState;
                }

                writeDsWorkspace(singClip->workspace, clipDsWs);

                // Write official sources
                const auto effectiveSinger = singingClip->singerInfo();
                auto sources = encodeDspxSingerSources(effectiveSinger, singingClip->speakerInfo(),
                                                       singingClip->speakerMixData());
                if (sources.has_value())
                    singClip->sources = sources;

                encodeNotes(singingClip->notes(), singClip->notes);
                encodeSingingParams(singingClip->params, singClip->params);
                track.clips.push_back(singClip);
            } else if (clip->clipType() == Clip::Audio) {
                const auto audioClip = dynamic_cast<AudioClip *>(clip);
                auto audioClipRef = std::make_shared<opendspx::AudioClip>();
                audioClipRef->name = clip->name().toStdString();
                audioClipRef->time.pos = clip->start() + clip->clipStart();
                audioClipRef->time.clipStart = clip->clipStart();
                audioClipRef->time.length = clip->length();
                audioClipRef->time.clipLen = clip->clipLen();
                audioClipRef->control.gain = clip->gain();
                audioClipRef->control.mute = clip->mute();
                auto audioPath = audioClip->path();
                auto pathInfo = audioClip->pathInfo();
                const auto referenceDirectory = audioClip->referenceDirectory();
                if (!path.isEmpty() && !referenceDirectory.isEmpty()) {
                    const QDir sourceDirectory(referenceDirectory);
                    if (!audioPath.isEmpty() && QDir::isRelativePath(audioPath))
                        audioPath = QDir::cleanPath(sourceDirectory.absoluteFilePath(audioPath));
                    // Preserve the fallback location even while the source file is missing.
                    pathInfo.relativeDir = QFileInfo(path).absoluteDir().relativeFilePath(
                        sourceDirectory.absoluteFilePath(pathInfo.relativeDir));
                } else {
                    pathInfo.relativeDir = DiffscopeAudioWorkspace::relativeDirFor(audioPath, path);
                }
                audioClipRef->path = audioPath.toStdString();
                auto workspace = clip->workspace();
                DiffscopeAudioWorkspace::write(workspace, pathInfo, audioPath);
                for (const auto &[key, value] : workspace.asKeyValueRange()) {
                    audioClipRef->workspace[key.toStdString()] =
                        JsonStdc::fromQJsonValue(value).toObject();
                }
                track.clips.push_back(audioClipRef);
            }
        }
    };

    auto encodeTracks = [&](const AppModel *model_, opendspx::Model &dspx) {
        for (const auto dsTrack : model_->tracks()) {
            opendspx::Track track;
            track.name = dsTrack->name().toStdString();
            track.control.gain = dsTrack->control().gain();
            track.control.pan = dsTrack->control().pan();
            track.control.mute = dsTrack->control().mute();
            track.control.solo = dsTrack->control().solo();

            // Write track DS workspace (singer/speaker)
            QJsonObject trackDsWs;
            trackDsWs["schemaVersion"] = kDsWorkspaceSchemaVersion;

            auto singerObj = encodeSingerInfoForWorkspace(dsTrack->singerInfo(), true);
            if (!singerObj.isEmpty())
                trackDsWs["singer"] = singerObj;

            auto speakerObj = encodeSpeakerInfoForWorkspace(dsTrack->speakerInfo());
            if (!speakerObj.isEmpty())
                trackDsWs["speaker"] = speakerObj;

            trackDsWs["colorIndex"] = dsTrack->colorIndex();

            auto trackSpeakerMixObj = encodeSpeakerMixDataForWorkspace(dsTrack->speakerMixData());
            if (!trackSpeakerMixObj.isEmpty())
                trackDsWs["speakerMix"] = trackSpeakerMixObj;

            writeDsWorkspace(track.workspace, trackDsWs);

            encodeClips(dsTrack, track);
            dspx.content.tracks.push_back(track);
        }
    };

    opendspx::Model dspxModel;
    dspxModel.content.global.centShift = 0; // TODO: where should I use centShift in the editor?
    const auto masterControl = model->masterControl();
    dspxModel.content.master.control.gain = masterControl.gain();
    dspxModel.content.master.control.pan = masterControl.pan();
    dspxModel.content.master.control.mute = masterControl.mute();
    auto &timeline = dspxModel.content.timeline;
    for (const auto &tempo : model->timeline().tempos())
        timeline.tempos.push_back(opendspx::Tempo{tempo.pos, tempo.value});
    for (const auto &signature : model->timeline().timeSignatures())
        timeline.timeSignatures.push_back(opendspx::TimeSignature{
            signature.barIndex, signature.numerator, signature.denominator});

    encodeTracks(model, dspxModel);

    const auto loopSettings = loopSettingsToSave();
    dspxModel.content.workspace["loop"] =
        JsonStdc::fromQJsonValue(loopSettings.serialize()).toObject();

    return dspxModel;
}

bool DspxProjectConverter::save(const QString &path, AppModel *model, QString &errMsg) {
    const auto dspxModel = encodeProject(path, model);

    auto saveModelToFile = [](const opendspx::Model &model_, const QString &filePath,
                              QString &msg) -> bool {
        opendspx::SerializationErrorList errors;
        std::stringstream ss(std::ios::out);
        opendspx::Serializer::serialize(ss, model_, errors, opendspx::Serializer::CheckError);

        // Reject the write entirely when serialization fails validation, so an
        // invalid model can never leave a partially-written file on disk.
        if (!errors.empty()) {
            QTextStream stream(&msg, QIODeviceBase::WriteOnly | QIODeviceBase::Text);
            stream << QCoreApplication::translate("DspxProjectConverter",
                                                  "Serialization errors occurred:")
                   << '\n';
            for (const auto &err : errors) {
                stream << "0x" << Qt::hex << err->type();
                QString jsonPath;
                if (err->type() == opendspx::SerializationError::RangeConstraintViolation) {
                    jsonPath = QString::fromStdString(
                        std::static_pointer_cast<opendspx::RangeConstraintViolationError>(err)
                            ->path());
                } else if (err->type() == opendspx::SerializationError::InvalidRatioPartition) {
                    jsonPath = QString::fromStdString(
                        std::static_pointer_cast<opendspx::InvalidRatioPartitionError>(err)
                            ->path());
                } else if (err->type() == opendspx::SerializationError::PartCountNotMatch) {
                    jsonPath = QString::fromStdString(
                        std::static_pointer_cast<opendspx::PartCountNotMatchError>(err)->path());
                } else if (err->type() == opendspx::SerializationError::EmptySingerMixing) {
                    jsonPath = QString::fromStdString(
                        std::static_pointer_cast<opendspx::EmptySingerMixingError>(err)->path());
                }
                if (!jsonPath.isEmpty()) {
                    stream << QCoreApplication::translate("DspxProjectConverter", " at %1")
                                  .arg(jsonPath);
                }
                stream << "\n";
            }
            return false;
        }

        QSaveFile file(filePath);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly)) {
            msg += QCoreApplication::translate("DspxProjectConverter",
                                               "Failed to open file for writing: %1")
                       .arg(filePath);
            return false;
        }

        auto jsonData = QByteArray::fromStdString(ss.str());

        if (file.write(jsonData) != jsonData.size()) {
            file.cancelWriting();
            msg += QCoreApplication::translate("DspxProjectConverter",
                                               "Failed to write all data to file: %1")
                       .arg(filePath);
            return false;
        }
        if (!file.flush()) {
            file.cancelWriting();
            msg += QCoreApplication::translate("DspxProjectConverter", "Failed to flush file: %1")
                       .arg(filePath);
            return false;
        }
        if (!file.commit()) {
            msg += QCoreApplication::translate("DspxProjectConverter", "Failed to commit file: %1")
                       .arg(filePath);
            msg += QStringLiteral("\n%1").arg(file.errorString());
            return false;
        }

        return true;
    };

    QString errorMsg;
    const auto returnCode = saveModelToFile(dspxModel, path, errorMsg);

    if (!returnCode) {
        errMsg = errorMsg;
        return false;
    }
    return true;
}
