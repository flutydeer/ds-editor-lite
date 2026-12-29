#ifndef APPMODELUTILS_H
#define APPMODELUTILS_H

#include <QList>
#include <optional>
#include <utility>

class Curve;
class DrawCurve;
struct DrawCurveSampleBudget;
class Note;

using NoteList = QList<Note *>;
using DrawCurveList = QList<DrawCurve *>;

namespace AppModelUtils {
    void copyNotes(const NoteList &source, NoteList &target);

    void copyCurves(const QList<Curve *> &source, QList<Curve *> &target);
    void copyCurves(const QList<DrawCurve *> &source, QList<DrawCurve *> &target);
    // Interpolate within [localStart, localEndTick), holding the last sample to the end.
    [[nodiscard]] int curveValueAt(const DrawCurve &curve, int tick);
    DrawCurveList curvesIn(const DrawCurveList &container, int startTick, int endTick);
    // A rejected edit leaves its inputs unchanged.
    [[nodiscard]] std::optional<DrawCurveList> tryMergeCurves(const DrawCurveList &original,
                                                              const DrawCurveList &edited,
                                                              DrawCurveSampleBudget budget);
    [[nodiscard]] std::optional<bool> tryEraseDrawCurveRange(DrawCurveList &target, int startTick,
                                                             int endTick,
                                                             DrawCurveSampleBudget budget);
    DrawCurveList mergeCurves(const DrawCurveList &original, const DrawCurveList &edited);
    // Gesture edits cannot introduce a finer grid in persisted parameters.
    [[nodiscard]] std::optional<bool> eraseDrawCurveRange(DrawCurveList &target, int startTick,
                                                          int endTick);
    // 合并自动参数和手绘参数
    DrawCurve getResultCurve(const DrawCurve &original, const DrawCurveList &edited);
    // 合并仅有手绘的参数（如包络）
    DrawCurve getResultCurve(std::pair<int, int> tickRange, int baseValue,
                             const DrawCurveList &edited);
    DrawCurveList getDrawCurves(const QList<Curve *> &curves);
};

#endif // APPMODELUTILS_H
