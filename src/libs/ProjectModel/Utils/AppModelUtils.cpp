#include <lite/ProjectModel/Utils/AppModelUtils.h>

#include <lite/Support/MathUtils.h>
#include <lite/ProjectModel/SingingClipSlicer/SingingClipSlicerGlobal.h>
#include <lite/ProjectModel/AppModel/Curve.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/AnchorCurve.h>
#include <lite/ProjectModel/AppModel/Note.h>

#include <algorithm>
#include <memory>
#include <numeric>

namespace {
    qint64 alignedTickAtOrAfter(const int tick, const int origin, const int step) {
        auto remainder = (qint64(tick) - origin) % step;
        if (remainder < 0)
            remainder += step;
        return remainder == 0 ? tick : qint64(tick) + step - remainder;
    }

    DrawCurve *resampleCurve(const DrawCurve &curve, const int startTick, const int endTick,
                             const int step) {
        if (curve.localStart() == startTick && curve.localEndTick() == endTick &&
            curve.step == step)
            return new DrawCurve(curve);

        auto *result = new DrawCurve(curve);
        result->step = step;
        result->setLocalStart(startTick);

        QList<int> values;
        values.reserve((qint64(endTick) - startTick + step - 1) / step);
        for (qint64 tick = startTick; tick < endTick; tick += step)
            values.append(AppModelUtils::curveValueAt(curve, static_cast<int>(tick)));
        result->setValues(values);
        return result;
    }

    DrawCurve *resampleCurve(const DrawCurve &curve, const int step) {
        return resampleCurve(curve, curve.localStart(), curve.localEndTick(), step);
    }

}

int AppModelUtils::curveValueAt(const DrawCurve &curve, const int tick) {
    Q_ASSERT(curve.step > 0 && tick >= curve.localStart() && tick < curve.localEndTick());
    const auto offset = qint64(tick) - curve.localStart();
    const auto index = offset / curve.step;
    const auto &values = curve.values();
    const auto remainder = offset % curve.step;
    if (!remainder || index == values.size() - 1)
        return values.at(index);
    const auto left = values.at(index);
    const auto right = values.at(index + 1);
    return qRound(left + (static_cast<double>(right) - left) * remainder / curve.step);
}

void AppModelUtils::copyNotes(const NoteList &source, NoteList &target) {
    target.clear();
    for (const auto &note : source) {
        const auto newNote = new Note;
        newNote->setClip(note->clip());
        newNote->setLocalStart(note->localStart());
        newNote->setLength(note->length());
        newNote->setKeyIndex(note->keyIndex());
        newNote->setLyric(note->lyric());
        newNote->setPronunciation(note->pronunciation());
        newNote->setPronCandidates(note->pronCandidates());
        newNote->setPhonemes(note->phonemes());
        newNote->setLanguage(note->language());
        newNote->setLineFeed(note->lineFeed());
        target.append(newNote);
    }
}

void AppModelUtils::copyCurves(const QList<Curve *> &source, QList<Curve *> &target) {
    for (const auto curve : target)
        delete curve;
    target.clear();
    for (const auto curve : source) {
        if (curve->type() == Curve::Draw)
            target.append(new DrawCurve(*dynamic_cast<DrawCurve *>(curve)));
        else if (curve->type() == Curve::Anchor)
            target.append(new AnchorCurve(*dynamic_cast<AnchorCurve *>(curve)));
    }
}

void AppModelUtils::copyCurves(const QList<DrawCurve *> &source, QList<DrawCurve *> &target) {
    for (const auto curve : target)
        delete curve;
    target.clear();
    for (const auto curve : source)
        target.append(new DrawCurve(*curve));
}

DrawCurveList AppModelUtils::curvesIn(const DrawCurveList &container, const int startTick,
                                      const int endTick) {
    DrawCurveList result;
    ProbeLine line(startTick, endTick);
    for (const auto &curve : container) {
        if (!curve->isEmpty() && curve->isOverlappedWith(&line))
            result.append(curve);
    }
    return result;
}

DrawCurveList AppModelUtils::mergeCurves(const DrawCurveList &original,
                                         const DrawCurveList &edited) {
    auto merged = tryMergeCurves(original, edited, {});
    if (merged)
        return std::move(*merged);
    DrawCurveList unchanged;
    copyCurves(original, unchanged);
    return unchanged;
}

std::optional<DrawCurveList> AppModelUtils::tryMergeCurves(const DrawCurveList &original,
                                                           const DrawCurveList &edited,
                                                           DrawCurveSampleBudget budget) {
    DrawCurveList result;
    copyCurves(original, result);

    for (const auto &editedCurve : edited) {
        if (editedCurve->isEmpty())
            continue;
        if (!editedCurve->hasValidRange()) {
            qDeleteAll(result);
            return std::nullopt;
        }
        auto newCurve = std::make_unique<DrawCurve>(*editedCurve);
        const auto overlapped =
            curvesIn(result, editedCurve->localStart(), editedCurve->localEndTick());
        for (auto *curve : overlapped) {
            if (!newCurve->mergeWithCurrentPriority(*curve, &budget)) {
                qDeleteAll(result);
                return std::nullopt;
            }
            result.removeOne(curve);
            delete curve;
        }
        MathUtils::binaryInsert(result, newCurve.release());
    }
    return result;
}

std::optional<bool> AppModelUtils::eraseDrawCurveRange(DrawCurveList &target, int startTick,
                                                       int endTick) {
    return tryEraseDrawCurveRange(target, startTick, endTick,
                                  {.requiredStep = DrawCurve::DefaultStep});
}

std::optional<bool> AppModelUtils::tryEraseDrawCurveRange(DrawCurveList &target, int startTick,
                                                          int endTick,
                                                          DrawCurveSampleBudget budget) {
    if (startTick > endTick)
        std::swap(startTick, endTick);
    if (startTick == endTick)
        return false;

    const auto overlapped = curvesIn(target, startTick, endTick);
    QList<int> steps;
    steps.reserve(overlapped.size());
    for (const auto *curve : overlapped) {
        if (!curve->hasValidRange())
            return std::nullopt;
        const auto curveStart = curve->localStart();
        const auto curveEnd = curve->localEndTick();
        auto commonStep = curve->step;
        if (startTick > curveStart && startTick < curveEnd)
            commonStep = std::gcd(commonStep, qint64(startTick) - curveStart);
        if (endTick > curveStart && endTick < curveEnd)
            commonStep = std::gcd(commonStep, qint64(endTick) - curveStart);
        if (commonStep != curve->step &&
            !budget.reserve(commonStep, (qint64(curveEnd) - curveStart) / commonStep))
            return std::nullopt;
        steps.append(commonStep);
    }
    for (qsizetype index = 0; index < overlapped.size(); ++index) {
        auto *curve = overlapped.at(index);
        const auto commonStep = steps.at(index);
        if (commonStep != curve->step) {
            auto *normalized = resampleCurve(*curve, commonStep);
            target[target.indexOf(curve)] = normalized;
            delete curve;
            curve = normalized;
        }

        if (curve->localStart() >= startTick && curve->localEndTick() <= endTick) {
            target.removeOne(curve);
            delete curve;
        } else if (curve->localStart() < startTick && curve->localEndTick() > endTick) {
            auto *rightCurve = new DrawCurve;
            rightCurve->step = curve->step;
            rightCurve->setClip(curve->Curve::clip());
            rightCurve->setLocalStart(endTick);
            rightCurve->setValues(curve->mid(endTick));
            curve->eraseTailFrom(startTick);
            MathUtils::binaryInsert(target, rightCurve);
        } else {
            curve->erase(startTick, endTick);
        }
    }
    return !overlapped.isEmpty();
}

DrawCurve AppModelUtils::getResultCurve(const DrawCurve &original, const DrawCurveList &edited) {
    DrawCurve result = original;
    if (result.isEmpty() || result.step <= 0)
        return result;

    DrawCurveList curvesToMerge;
    for (const auto &curve : edited) {
        if (!curve || curve->isEmpty() || curve->step <= 0 || !curve->isOverlappedWith(&result))
            continue;

        const auto clippedStart = std::max(curve->localStart(), original.localStart());
        const auto clippedEnd = std::min(curve->localEndTick(), original.localEndTick());
        const auto alignedStart =
            alignedTickAtOrAfter(clippedStart, original.localStart(), original.step);
        if (alignedStart < clippedEnd)
            curvesToMerge.append(
                resampleCurve(*curve, static_cast<int>(alignedStart), clippedEnd, original.step));
    }
    for (const auto &curve : curvesToMerge) {
        result.mergeWithOtherPriority(*curve);
        delete curve;
    }
    return result;
}

DrawCurve AppModelUtils::getResultCurve(const std::pair<int, int> tickRange, const int baseValue,
                                        const DrawCurveList &edited) {
    const auto startTick = MathUtils::round(tickRange.first, 5);
    const auto endTick = MathUtils::round(tickRange.second, 5);
    DrawCurve baseCurve;
    baseCurve.setLocalStart(startTick);
    for (int i = startTick; i < endTick; i += 5)
        baseCurve.appendValue(baseValue);

    DrawCurve result = getResultCurve(baseCurve, edited);
    return result;
}

DrawCurveList AppModelUtils::getDrawCurves(const QList<Curve *> &curves) {
    DrawCurveList result;
    for (const auto curve : curves)
        if (curve->type() == Curve::Draw)
            result.append(static_cast<DrawCurve *>(curve));
    return result;
}
