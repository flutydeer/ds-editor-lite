#ifndef VOLUMEUTILS_H
#define VOLUMEUTILS_H

#include <QtGlobal>
#include <QLocale>
#include <QString>
#include <cmath>

class VolumeUtils {
public:
    static constexpr double minGain = -54.0;
    static constexpr double maxGain = 6.0;

    static QString gainText(double gain) {
        if (gain <= minGain)
            return QStringLiteral("-∞");
        const QLocale locale;
        if (qAbs(gain) < 0.05)
            return locale.toString(0.0, 'f', 1);
        const auto value = locale.toString(qAbs(gain), 'f', 1);
        if (gain > 0.05)
            return u'+' + value;
        if (gain < -0.05)
            return u'-' + value;
        return value;
    }

    static double linearTodB(const double volume) {
        if (volume > 0)
            return qMax(20 * std::log10(volume), -70.0);
        return -70;
    }

    static double dBToLinear(const double gain) {
        if (gain <= -70)
            return 0;
        return std::pow(10, gain / 20.0);
    }

    static bool tryParseGainText(const QString &text, double &gain) {
        const auto value = text.trimmed();
        if (value == QStringLiteral("-∞")) {
            gain = minGain;
            return true;
        }
        bool ok = false;
        const auto parsed = QLocale().toDouble(value, &ok);
        if (!ok || !std::isfinite(parsed))
            return false;
        gain = parsed;
        return true;
    }

    static double clampGain(const double gain) {
        return gain < minGain ? minGain : gain > maxGain ? maxGain : gain;
    }
};


#endif // VOLUMEUTILS_H
