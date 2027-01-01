#ifndef SINGER_IDENTIFIER_H
#define SINGER_IDENTIFIER_H

#include <QString>
#include <QVersionNumber>
#include <QHashFunctions>
#include <QDebug>
#include <functional> // std::hash
#include <tuple>      // std::tie

#include <diffsinger/Bank/SingerRef.h>
#include <lite/Support/VersionUtils.h>

struct SingerIdentifier {
    QString singerId;
    QString packageId;
    QVersionNumber packageVersion;

    inline bool operator==(const SingerIdentifier &other) const {
        return singerId == other.singerId && packageId == other.packageId &&
               VersionUtils::normalized(packageVersion) ==
                   VersionUtils::normalized(other.packageVersion);
    }

    inline bool operator!=(const SingerIdentifier &other) const {
        return !(*this == other);
    }

    inline bool operator<(const SingerIdentifier &other) const {
        if (singerId != other.singerId || packageId != other.packageId)
            return std::tie(singerId, packageId) < std::tie(other.singerId, other.packageId);
        return VersionUtils::normalized(packageVersion) <
               VersionUtils::normalized(other.packageVersion);
    }

    inline bool operator>(const SingerIdentifier &other) const {
        return other < *this;
    }

    inline bool operator<=(const SingerIdentifier &other) const {
        return !(*this > other);
    }

    inline bool operator>=(const SingerIdentifier &other) const {
        return !(*this < other);
    }

    inline bool isEmpty() const noexcept {
        return singerId.isEmpty() && packageId.isEmpty() && packageVersion.isNull();
    }

    /// A malformed version must never reach the backend as an unversioned lookup.
    operator ds::bank::SingerRef() const {
        const auto version = VersionUtils::qt_to_stdc(packageVersion);
        if (!packageVersion.isNull() && !version)
            return {};
        return {
            packageId.toStdString(),
            singerId.toStdString(),
            version ? version->toString() : std::string{},
        };
    }
};

Q_DECLARE_TYPEINFO(SingerIdentifier, Q_RELOCATABLE_TYPE);

// qHash for Qt containers
inline size_t qHash(const SingerIdentifier &key, size_t seed = 0) noexcept {
    return ::qHashMulti(seed, key.singerId, key.packageId,
                        VersionUtils::normalized(key.packageVersion));
}

namespace std {
    template <>
    struct hash<SingerIdentifier> {
        size_t operator()(const SingerIdentifier &key) const noexcept {
            return static_cast<size_t>(::qHash(key));
        }
    };
}

Q_DECLARE_METATYPE(SingerIdentifier)

inline QDebug &operator<<(QDebug &debug, const SingerIdentifier &info) {
    QDebugStateSaver saver(debug);
    debug.nospace() << "SingerIdentifier(singerId=" << info.singerId << ", packageId=" << info.packageId
                    << ", packageVersion=" << info.packageVersion << ")";
    return debug;
}

#endif // SINGER_IDENTIFIER_H
