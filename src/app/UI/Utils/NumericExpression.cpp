#include "NumericExpression.h"
#include <QLocale>
#include <QtMath>
#include <tinyexpr.h>
#include <limits>

double NumericExpression::evaluate(QString text) {
    bool ok = false;
    const auto localized = QLocale().toDouble(text, &ok);
    if (ok)
        return localized;
    for (auto &ch : text) {
        if (ch.unicode() >= 0xff01 && ch.unicode() <= 0xff5e)
            ch = QChar(ch.unicode() - 0xfee0);
    }
    text.replace(QLocale().decimalPoint(), QStringLiteral("."));
    int error = 0;
    const auto result = te_interp(text.toUtf8(), &error);
    return error || !qIsFinite(result) ? std::numeric_limits<double>::quiet_NaN() : result;
}
