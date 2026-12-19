#pragma once

#include <QString>

namespace NumericExpression {
    // Returns NaN for incomplete input and values that cannot be represented.
    double evaluate(QString text);
}
