#include "DrawCurveEditUtils.h"

#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/Utils/AppModelUtils.h>
#include <lite/Support/MathUtils.h>

#include <algorithm>
#include <limits>

namespace {
    struct LineRun {
        int startTick = 0;
        QList<int> values;
    };

    bool canMerge(const DrawCurve *curve, const LineRun &line, const int step) {
        if (!curve || curve->isEmpty() || line.values.isEmpty())
            return false;
        if (curve->step != step || (qint64(line.startTick) - curve->localStart()) % step != 0)
            return false;
        const auto lineEnd = line.startTick + line.values.size() * step;
        return lineEnd >= curve->localStart() && curve->localEndTick() >= line.startTick;
    }

    bool prepareOverlappingCurve(DrawCurve &curve, const LineRun &run,
                                 DrawCurveSampleBudget &budget) {
        if (!curve.hasValidRange())
            return false;
        constexpr auto step = DrawCurve::DefaultStep;
        const auto runEnd = run.startTick + run.values.size() * step;
        const auto start = curve.localStart();
        const auto end = curve.localEndTick();
        if (run.startTick <= start && runEnd >= end)
            return true;

        // Preserve the original extent and phase on both sides of a partial edit.
        if ((qint64(start) - run.startTick) % step || (qint64(end) - run.startTick) % step)
            return false;
        if (curve.step == step)
            return true;

        const auto count = (qint64(end) - start) / step;
        if (!budget.reserve(step, count))
            return false;
        QList<int> values;
        values.reserve(count);
        for (auto tick = start; tick < end; tick += step)
            values.append(AppModelUtils::curveValueAt(curve, tick));
        if (curve.step % step != 0) {
            DrawCurve projected(curve);
            projected.step = step;
            projected.setValues(values);
            for (auto tick = start; tick < end; tick += curve.step) {
                if ((tick < run.startTick || tick >= runEnd) &&
                    AppModelUtils::curveValueAt(projected, tick) !=
                        AppModelUtils::curveValueAt(curve, tick))
                    return false;
            }
        }
        curve.step = step;
        curve.setValues(values);
        return true;
    }
}

DrawCurveEditUtils::StrokeMode DrawCurveEditUtils::strokeMode(Qt::MouseButton button, bool erasing,
                                                              bool tracing) {
    if (button == Qt::LeftButton) {
        if (erasing)
            return StrokeMode::Erase;
        return tracing ? StrokeMode::Trace : StrokeMode::Draw;
    }
    if (button == Qt::RightButton && !erasing && !tracing)
        return StrokeMode::Erase;
    return StrokeMode::None;
}

std::pair<int, int> DrawCurveEditUtils::strokeTickRange(const int previousTick,
                                                        const int currentTick) {
    return std::minmax(previousTick, currentTick);
}

DrawCurveEditUtils::StrokeState DrawCurveEditUtils::beginStroke(const QList<DrawCurve *> &curves,
                                                                const QPoint &mouseDownPosition) {
    StrokeState state;
    state.mouseDownPosition = mouseDownPosition;
    for (auto *curve : curves) {
        if (curve && curve->localStart() <= mouseDownPosition.x() &&
            curve->localEndTick() > mouseDownPosition.x()) {
            state.editingCurve = curve;
            break;
        }
    }
    state.drawOnInterval = state.editingCurve == nullptr;
    return state;
}

std::optional<bool> DrawCurveEditUtils::updateStroke(QList<DrawCurve *> &curves, StrokeState &state,
                                                     const QPoint &previousPosition,
                                                     const QPoint &currentPosition,
                                                     const ValueProvider &valueAtTick) {
    if (previousPosition.x() == currentPosition.x())
        return false;

    const auto [startTick, endTick] = strokeTickRange(previousPosition.x(), currentPosition.x());
    constexpr auto step = DrawCurve::DefaultStep;

    const auto sampleStart = startTick;
    DrawCurveSampleBudget budget{.requiredStep = step};
    const auto sampleCount = (qint64(endTick) - sampleStart + step - 1) / step;
    if (qint64(sampleStart) + (sampleCount + 1) * step > std::numeric_limits<int>::max() ||
        !budget.reserve(step, sampleCount))
        return std::nullopt;
    QList<LineRun> runs;
    for (auto tick = sampleStart; tick < endTick; tick += step) {
        const auto value = valueAtTick(tick);
        if (!value)
            continue;
        if (runs.isEmpty() || runs.last().startTick + runs.last().values.size() * step != tick)
            runs.append(LineRun{tick, {}});
        runs.last().values.append(*value);
    }
    if (runs.isEmpty())
        return false;

    const auto forward = previousPosition.x() < currentPosition.x();
    for (qsizetype i = 0; i < runs.size(); ++i) {
        const auto &run = forward ? runs.at(i) : runs.at(runs.size() - i - 1);
        const auto runEnd = run.startTick + run.values.size() * step;
        const auto overlapped = AppModelUtils::curvesIn(curves, run.startTick, runEnd);
        for (auto *curve : overlapped) {
            if (!prepareOverlappingCurve(*curve, run, budget))
                return std::nullopt;
        }
        auto *editingCurve = canMerge(state.editingCurve, run, step) ? state.editingCurve : nullptr;
        if (!editingCurve) {
            for (auto *curve : overlapped) {
                if (canMerge(curve, run, step)) {
                    editingCurve = curve;
                    break;
                }
            }
        }
        if (!editingCurve) {
            auto seedTick = forward ? run.startTick : runEnd;
            auto seedValue = valueAtTick(seedTick);
            if (!state.newCurveCreated && state.drawOnInterval) {
                const auto mouseDownValue = valueAtTick(state.mouseDownPosition.x());
                const auto seedEnd = state.mouseDownPosition.x() + step;
                if (mouseDownValue && runEnd >= state.mouseDownPosition.x() &&
                    seedEnd >= run.startTick) {
                    seedTick = state.mouseDownPosition.x();
                    seedValue = mouseDownValue;
                }
            }
            // A backward stroke may include the mouse-down sample just past the run.
            // Do not let that extra cell overlap an untouched neighbouring curve.
            const bool extraCell = seedTick < run.startTick || seedTick >= runEnd;
            if (!seedValue ||
                (extraCell &&
                 !AppModelUtils::curvesIn(curves, seedTick, seedTick + step).isEmpty())) {
                seedTick = run.startTick + (run.values.size() - 1) * step;
                seedValue = run.values.last();
            }

            editingCurve = new DrawCurve;
            editingCurve->step = step;
            editingCurve->setLocalStart(seedTick);
            editingCurve->appendValue(*seedValue);
            MathUtils::binaryInsert(curves, editingCurve);
            state.newCurveCreated = true;
        }

        DrawCurve line(-1);
        line.step = step;
        line.setLocalStart(run.startTick);
        line.setValues(run.values);
        if (!editingCurve->mergeWithOtherPriority(line))
            return std::nullopt;

        for (auto *curve : overlapped) {
            if (curve == editingCurve)
                continue;
            if (!editingCurve->mergeWithCurrentPriority(*curve, &budget))
                return std::nullopt;
            curves.removeOne(curve);
            delete curve;
        }
        state.editingCurve = editingCurve;
    }
    return true;
}

std::optional<int> DrawCurveEditUtils::generatedValueAt(const QList<DrawCurve *> &curves,
                                                        const int tick) {
    for (const auto *curve : curves) {
        if (!curve || curve->isEmpty())
            continue;
        if (curve->step > 0 && curve->localStart() <= tick && curve->localEndTick() > tick)
            return AppModelUtils::curveValueAt(*curve, tick);
        if (curve->localStart() > tick)
            break;
    }
    return std::nullopt;
}

DrawCurveEditUtils::GeneratedCurveSnapshot::~GeneratedCurveSnapshot() {
    clear();
}

void DrawCurveEditUtils::GeneratedCurveSnapshot::capture(const QList<DrawCurve *> &curves) {
    AppModelUtils::copyCurves(curves, m_curves);
}

void DrawCurveEditUtils::GeneratedCurveSnapshot::clear() {
    qDeleteAll(m_curves);
    m_curves.clear();
}

std::optional<int> DrawCurveEditUtils::GeneratedCurveSnapshot::valueAt(const int tick) const {
    return generatedValueAt(m_curves, tick);
}
