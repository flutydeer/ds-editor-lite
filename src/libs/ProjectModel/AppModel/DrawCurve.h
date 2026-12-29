#ifndef DRAWCURVE_H
#define DRAWCURVE_H

#include <QList>

#include <lite/ProjectModel/AppModel/Curve.h>

// Only newly expanded grids consume this budget. Existing samples can be reused as-is.
struct DrawCurveSampleBudget {
    qsizetype remaining = 1 << 20;
    int requiredStep = 0;

    bool reserve(int step, qint64 count);
};

class DrawCurve final : public Curve {
public:
    DrawCurve() = default;

    explicit DrawCurve(const int id) : Curve(id) {
    }

    DrawCurve(const DrawCurve &other) = default;

    CurveType type() const override {
        return Draw;
    }

    // Samples are relative to localStart(), which may be any integer tick.
    static constexpr int DefaultStep = 5;
    int step = DefaultStep;
    bool hasValidRange() const;
    const QList<int> &values() const;
    bool isEmpty() const;
    QList<int> mid(int tick) const;
    void clip(int clipStart, int clipEnd);
    void setValues(const QList<int> &values);
    void insertValue(int index, int value);
    void insertValues(int index, const QList<int> &values);
    void removeValueRange(qsizetype i, qsizetype n);
    void clearValues();
    void appendValue(int value);
    void replaceValue(int index, int value);
    bool mergeWithCurrentPriority(const DrawCurve &other, DrawCurveSampleBudget *budget = nullptr);
    bool mergeWithOtherPriority(const DrawCurve &other);
    void erase(int otherStart, int otherEnd);
    void eraseTail(qint64 length);
    void eraseTailFrom(int tick);

    int localEndTick() const override;

    friend bool operator==(const DrawCurve &lhs, const DrawCurve &rhs);
    friend bool operator!=(const DrawCurve &lhs, const DrawCurve &rhs);

private:
    QList<int> m_values;
};



#endif // DRAWCURVE_H
