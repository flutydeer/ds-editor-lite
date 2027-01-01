#include "VersionUtils.h"

namespace VersionUtils {
    QVersionNumber normalized(const QVersionNumber &version) {
        if (version.isNull() || version.segmentCount() > 4)
            return version;
        const auto compact = version.normalized();
        return compact.segmentCount() >= 2 ? compact : QVersionNumber(version.majorVersion(), 0);
    }

    QVersionNumber parse(const QString &text) {
        qsizetype suffix = 0;
        const auto version = QVersionNumber::fromString(text, &suffix);
        return suffix == text.size() ? normalized(version) : QVersionNumber{};
    }

    std::optional<stdc::VersionNumber> qt_to_stdc(const QVersionNumber &version) {
        if (version.isNull() || version.segmentCount() > 4)
            return std::nullopt;
        for (qsizetype i = 0; i < version.segmentCount(); ++i) {
            if (version.segmentAt(i) < 0)
                return std::nullopt;
        }
        return stdc::VersionNumber(version.majorVersion(), version.minorVersion(),
                                   version.microVersion(), version.segmentAt(3));
    }

    QVersionNumber stdc_to_qt(const stdc::VersionNumber &version) {
        return normalized(
            QVersionNumber{version.major(), version.minor(), version.patch(), version.tweak()});
    }
}
