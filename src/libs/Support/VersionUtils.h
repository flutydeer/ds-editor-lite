#ifndef VERSION_UTILS_H
#define VERSION_UTILS_H

#include <QVersionNumber>
#include <stdcorelib/support/versionnumber.h>
#include <optional>

namespace VersionUtils {
    // Canonical keys use at least major.minor. Keep absent and unsupported versions distinct.
    QVersionNumber normalized(const QVersionNumber &version);
    QVersionNumber parse(const QString &text);
    std::optional<stdc::VersionNumber> qt_to_stdc(const QVersionNumber &version);
    QVersionNumber stdc_to_qt(const stdc::VersionNumber &version);
}

#endif // VERSION_UTILS_H
