#include "TrackClipLayer.h"
#include "ClipHandleGeometry.h"
#include "TrackClipGesture.h"
#include "Controller/AudioDecodingController.h"
#include "Global/TracksEditorGlobal.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Utils/SpeakerMixDisplayUtils.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/Common/EditorViewportController.h"
#include "Utils/UiLanguageManager.h"

#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QLocale>
#include <QSet>
#include <algorithm>
#include <utility>

using namespace TracksEditorGlobal;

namespace {
    QString commonClipTitle(const Clip::ClipCommonProperties &properties, const int id,
                            const double scaleX, const double scaleY) {
        const auto showDebug = appOptions->developer()->showClipDebugInfo;
        const auto control = (showDebug ? QStringLiteral("id: %1 ").arg(id) : QString()) +
                             QStringLiteral("%1 %2dB ")
                                 .arg(properties.name, QLocale().toString(properties.gain));
        if (!showDebug)
            return control;
        return control + QStringLiteral("s: %1 l: %2 cs: %3 cl: %4 sx: %5 sy: %6")
                             .arg(properties.start)
                             .arg(properties.length)
                             .arg(properties.clipStart)
                             .arg(properties.clipLen)
                             .arg(scaleX)
                             .arg(scaleY);
    }

    template <class Source>
    QString voiceTitle(const Source &source) {
        const auto singer =
            source.singerInfo().displayName(UiLanguageManager::currentBcp47Candidates());
        const auto speaker = SpeakerMixDisplayUtils::speakerDisplayName(
            source.singerInfo(), source.speakerInfo(), source.speakerMixData());
        return QStringLiteral("%1%2 ").arg(
            singer.isEmpty() ? TrackCanvasItem::tr("(No singer)") : singer,
            speaker.isEmpty() ? QString() : QStringLiteral(" / ") + speaker);
    }

    QVector<EditorPreview::Note> previewNotes(const SingingClip &clip, bool active) {
        QVector<EditorPreview::Note> notes;
        notes.reserve(clip.notes().count());
        for (const auto *note : clip.notes())
            notes.append({note->id(), note->localStart(), note->length(), note->keyIndex()});
        return SingingClipPreview::projectNotes(notes, active,
                                                appStatus->pianoRollNoteEditPreview.get(),
                                                appStatus->pianoRollNoteErasePreview.get());
    }
}

QRectF TrackClipLayer::modelRect(const EditorViewportController &viewport,
                                 const Clip::ClipCommonProperties &properties, int row) {
    const auto left = viewport.tickToSceneX(properties.start + properties.clipStart);
    const auto right =
        viewport.tickToSceneX(properties.start + properties.clipStart + properties.clipLen);
    const auto height = trackHeight * viewport.verticalScale();
    return {left, row * height, right - left, height};
}

QRectF TrackClipLayer::drawArea(double dpr) const {
    const auto rect = EditorItemGeometry::scaledRect(m_viewport.visibleSceneRect(), dpr);
    return rect.adjusted(-rect.width(), 0, rect.width(), 0);
}

TrackClipSnapshot TrackClipLayer::geometry(const Clip::ClipCommonProperties &props, int row,
                                           double dpr) const {
    ClipSnapshot result;
    result.trackIndex = row;
    result.contentStartTick = props.start;
    result.contentLength = props.length;
    result.visibleStartTick = props.start + props.clipStart;
    result.visibleEndTick = result.visibleStartTick + props.clipLen;
    result.muted = props.mute;
    result.modelPhysicalRect =
        EditorItemGeometry::scaledRect(modelRect(m_viewport, props, row), dpr);
    result.paintPhysicalRect = EditorItemGeometry::clipPaintRect(result.modelPhysicalRect, dpr);
    return result;
}

TrackClipSnapshot TrackClipLayer::clipGeometry(const Clip &clip, int row, double dpr,
                                               bool copy) const {
    const auto *placement = m_gesture.placement(clip.id(), copy);
    auto result = placement ? geometry(placement->properties, placement->trackIndex, dpr)
                            : geometry(Clip::ClipCommonProperties(clip), row, dpr);
    result.id = clip.id();
    result.type = clip.clipType();
    result.pastePreview = copy;
    result.active = !copy && appStatus->activeClipId == clip.id();
    result.titleEditing = !copy && clip.id() == m_editingTitle;
    const auto selection = m_gesture.selectionRect();
    result.selected =
        !copy &&
        (selection
             ? EditorItemGeometry::scaledRect(*selection, dpr).intersects(result.modelPhysicalRect)
             : appStatus->selectedClips.get().contains(clip.id()));
    return result;
}

TrackClipSnapshot TrackClipLayer::pasteGeometry(const PasteClip &clip, double dpr) const {
    auto result = geometry(clip.source.properties, clip.row, dpr);
    result.type = clip.source.type;
    result.pastePreview = true;
    return result;
}

std::optional<TrackClipSnapshot> TrackClipLayer::hitTest(const QPointF &position,
                                                         double dpr) const {
    const auto scene = m_viewport.viewportToScene(position);
    const auto physical = scene * dpr;
    // The selected clip's visible handles win over whatever is painted above
    // them. A neighbour covering a band must not turn the grab into a pan or
    // select the neighbour instead.
    if (const auto framed = framedClip(dpr)) {
        const auto model =
            ClipHandleGeometry::viewportModelRect(framed->modelPhysicalRect,
                                                  m_viewport.offset(), dpr);
        if (ClipHandleGeometry::sideBandContains(model, position))
            return framed;
    }
    const auto &tracks = appModel->tracks();
    const auto height = trackHeight * m_viewport.verticalScale();
    // Iterate in reverse paint order. During a move the clip can be drawn on another row.
    for (int row = int(tracks.size()) - 1; row >= 0; --row) {
        if (!m_gesture.hasMovedClips() &&
            (scene.y() < row * height || scene.y() > (row + 1) * height))
            continue;
        const auto &clips = tracks.at(row)->clips();
        for (auto it = clips.crbegin(); it != clips.crend(); ++it) {
            auto hit = clipGeometry(**it, row, dpr);
            if (hit.modelPhysicalRect.contains(physical))
                return hit;
        }
    }
    return std::nullopt;
}

std::optional<TrackClipSnapshot> TrackClipLayer::framedClip(const double dpr,
                                                            const bool touch) const {
    const auto selected = appStatus->selectedClips.get();
    if (selected.size() != 1)
        return std::nullopt;
    int row = -1;
    const auto *clip = appModel->findClipById(selected.constFirst(), row);
    if (!clip)
        return std::nullopt;
    auto snapshot = clipGeometry(*clip, row, dpr);
    if (snapshot.pastePreview ||
        !ClipHandleGeometry::frameVisible(touch, int(selected.size()), snapshot.titleEditing))
        return std::nullopt;
    return snapshot;
}

bool TrackClipLayer::clipHandlesVisible(const double dpr, const bool touch) const {
    return framedClip(dpr, touch).has_value();
}

std::optional<double> TrackClipLayer::previewKeyAt(const ClipSnapshot &clip, QPointF position,
                                                   double dpr) const {
    const auto preview = clip.previewRect(dpr);
    const auto physical = m_viewport.viewportToScene(position) * dpr;
    if (clip.type != IClip::Singing || !preview.contains(physical))
        return std::nullopt;
    const auto *singing = qobject_cast<const SingingClip *>(appModel->findClipById(clip.id));
    if (!singing)
        return std::nullopt;
    const auto notes = previewNotes(*singing, clip.active);
    const auto layout =
        SingingClipPreview::computeLayout(preview, SingingClipPreview::keyIndices(notes),
                                          SingingClipPreview::maximumNoteHeight * dpr);
    if (notes.isEmpty() || !layout.valid())
        return std::nullopt;
    return layout.keyIndexAt(physical.y());
}

QRectF TrackClipLayer::titleBandViewportRect(const ClipSnapshot &clip, double dpr) const {
    if (dpr <= 0.0)
        return {};
    // The title band and its hit region are defined in logical pixels.
    const auto logicalPaintRect = EditorItemGeometry::scaledRect(clip.paintPhysicalRect, 1.0 / dpr);
    if (!EditorItemGeometry::clipHasTitleStrip(logicalPaintRect))
        return {};
    const auto band = EditorItemGeometry::clipTitleBand(logicalPaintRect);
    if (band.isEmpty())
        return {};
    return band.translated(-m_viewport.offset());
}

TrackClipLayer::ClipPresentation TrackClipLayer::presentationOf(const ClipSnapshot &clip,
                                                                double dpr) const {
    const auto sceneRect = EditorItemGeometry::scaledRect(clip.modelPhysicalRect, 1.0 / dpr);
    return {clip.id,
            clip.type,
            clip.trackIndex,
            clip.contentStartTick,
            clip.contentLength,
            clip.visibleStartTick,
            clip.visibleEndTick,
            sceneRect.translated(-m_viewport.offset()),
            titleBandViewportRect(clip, dpr),
            clip.selected,
            clip.active,
            clip.titleEditing};
}

std::optional<TrackClipLayer::ClipPresentation> TrackClipLayer::presentation(int id,
                                                                             double dpr) const {
    int row = -1;
    const auto *clip = appModel->findClipById(id, row);
    if (!clip)
        return std::nullopt;
    const auto geometry = clipGeometry(*clip, row, dpr);
    if (!drawArea(dpr).intersects(geometry.paintPhysicalRect))
        return std::nullopt;
    return presentationOf(geometry, dpr);
}

QList<TrackClipLayer::ClipPresentation> TrackClipLayer::pastePresentations(double dpr) const {
    QList<ClipPresentation> result;
    const QRectF viewport(QPointF{}, m_viewport.viewportSize());
    for (const auto &clip : m_paste) {
        if (clip.row >= appModel->tracks().size())
            continue;
        const auto presentation = presentationOf(pasteGeometry(clip, dpr), dpr);
        if (viewport.intersects(presentation.viewportRect))
            result.append(presentation);
    }
    return result;
}

void TrackClipLayer::prepareClip(ClipSnapshot &result, const Clip &clip, int sourceRow,
                                 double dpr) {
    // A placement on the append row has no track yet, so retain the source track color.
    const auto row = result.trackIndex < appModel->tracks().size() ? result.trackIndex : sourceRow;
    result.colorIndex = appModel->tracks().at(row)->colorIndex();
    const auto *placement = m_gesture.placement(clip.id(), result.pastePreview);
    result.title =
        commonClipTitle(placement ? placement->properties : Clip::ClipCommonProperties(clip),
                        clip.id(), m_viewport.horizontalScale(), m_viewport.verticalScale());
    if (const auto *audio = qobject_cast<const AudioClip *>(&clip)) {
        result.loadState = audioDecodingController->loadState(audio);
        if (result.loadState != AppGlobal::AudioClipLoadState::Loaded)
            return;
        auto &sampler = m_samplers[result.id];
        if (!sampler)
            sampler = std::make_shared<AudioWaveformSampler>();
        sampler->setPath(audio->path());
        result.waveform = sampleAudioWaveform(*sampler, audio->audioInfo(), result, dpr);
    } else if (const auto *singing = qobject_cast<const SingingClip *>(&clip)) {
        result.title += voiceTitle(*singing);
        result.notes = previewNotes(*singing, result.active);
    }
}

void TrackClipLayer::preparePaste(ClipSnapshot &result, const PasteClip &clip, double dpr) {
    const auto *track = appModel->tracks().at(clip.row);
    result.colorIndex = track->colorIndex();
    result.title = commonClipTitle(clip.source.properties, -1, m_viewport.horizontalScale(),
                                   m_viewport.verticalScale());
    if (clip.source.type == IClip::Singing) {
        result.title += voiceTitle(*track);
        for (const auto &note : clip.source.notes)
            result.notes.append({-1, note.start, note.length, note.key});
    } else if (clip.sampler) {
        result.waveform = sampleAudioWaveform(*clip.sampler, clip.source.audioInfo, result, dpr);
    }
}

bool TrackClipLayer::append(const TrackClipRenderer &renderer) {
    const auto dpr = renderer.dpr;
    const auto area = drawArea(dpr);
    QVector<ClipSnapshot> ghosts;
    QSet<int> sampledIds;
    bool loading = false;
    const auto &tracks = appModel->tracks();
    for (int row = 0; row < tracks.size(); ++row) {
        for (const auto *clip : tracks.at(row)->clips()) {
            const auto appendClip = [&](bool copy) {
                auto snapshot = clipGeometry(*clip, row, dpr, copy);
                if (!area.intersects(snapshot.paintPhysicalRect))
                    return;
                prepareClip(snapshot, *clip, row, dpr);
                if (snapshot.type == IClip::Audio) {
                    if (snapshot.loadState == AppGlobal::AudioClipLoadState::Loaded)
                        sampledIds.insert(snapshot.id);
                    else if (snapshot.loadState == AppGlobal::AudioClipLoadState::Loading)
                        loading = true;
                }
                if (copy)
                    ghosts.append(std::move(snapshot));
                else
                    renderer.append(snapshot);
            };
            // A scrolled copy may be visible while its source is outside the viewport.
            if (m_gesture.placement(clip->id(), true))
                appendClip(true);
            appendClip(false);
        }
    }
    for (const auto &ghost : std::as_const(ghosts))
        renderer.append(ghost);
    for (const auto &clip : std::as_const(m_paste)) {
        auto preview = pasteGeometry(clip, dpr);
        if (clip.row >= tracks.size() || !area.intersects(preview.paintPhysicalRect))
            continue;
        preparePaste(preview, clip, dpr);
        renderer.append(preview);
    }
    if (const auto framed = framedClip(dpr))
        renderer.appendHandles(*framed);
    m_samplers.removeIf([&](auto it) { return !sampledIds.contains(it.key()); });
    return loading;
}

void TrackClipLayer::invalidateAudio(int id) {
    if (const auto sampler = m_samplers.value(id))
        sampler->invalidate();
}

void TrackClipLayer::invalidateTimeline() {
    for (const auto &sampler : std::as_const(m_samplers))
        sampler->invalidate();
    for (const auto &clip : std::as_const(m_paste))
        if (clip.sampler)
            clip.sampler->invalidate();
}

AudioWaveformSampler::Result TrackClipLayer::sampleAudioWaveform(AudioWaveformSampler &sampler,
                                                                 const AudioInfoModel &audioInfo,
                                                                 const ClipSnapshot &clip,
                                                                 const double dpr) const {
    const auto previewPhysical = clip.previewRect(dpr);
    const auto previewScene = QRectF(previewPhysical.left() / dpr, previewPhysical.top() / dpr,
                                     previewPhysical.width() / dpr, previewPhysical.height() / dpr);
    const auto &timeline = appModel->timeline();
    return sampler.sample({
        .audioInfo = &audioInfo,
        .timeline = &timeline,
        .materialStartTick = clip.contentStartTick,
        .visibleStartTick = clip.visibleStartTick,
        .previewSceneRect = previewScene,
        .visibleSceneRect = m_viewport.visibleSceneRect(),
        .horizontalScale = m_viewport.horizontalScale(),
        .pixelsPerQuarterNote = pixelsPerQuarterNote,
        .leftMarginPx = m_leftMarginPx,
        .devicePixelRatio = dpr,
    });
}

void TrackClipLayer::setPastePreview(const TrackPastePreviewData &data, int tick, int row) {
    m_paste.clear();
    if (data.clips.isEmpty() || appModel->tracks().isEmpty())
        return;
    auto firstStart = data.clips.first().properties.start;
    for (const auto &clip : data.clips)
        firstStart = std::min(firstStart, clip.properties.start);
    const int last = int(appModel->tracks().size()) - 1;
    for (const auto &source : data.clips) {
        PasteClip clip{source, std::clamp(row + source.trackIndexOffset, 0, last), {}};
        clip.source.properties.start += tick - firstStart;
        if (source.type == IClip::Audio && !source.audioPath.isEmpty()) {
            clip.sampler = std::make_shared<AudioWaveformSampler>();
            clip.sampler->setPath(source.audioPath);
        }
        m_paste.append(std::move(clip));
    }
}

bool TrackClipLayer::clearPastePreview() {
    if (m_paste.isEmpty())
        return false;
    m_paste.clear();
    return true;
}
