#pragma once

#include <QBuffer>
#include <QIcon>
#include <QUrl>

enum class DialogIcon { None, Information, Warning, Critical, Question };
inline constexpr int dialogIconSize = 32;
QUrl dialogIconSource(DialogIcon kind, int side, qreal dpr);

inline QString quickIconSource(const QIcon &icon, QSize size, qreal dpr, QIcon::Mode mode) {
    if (icon.isNull())
        return {};
    const auto pixmap = icon.pixmap(size, dpr, mode);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!pixmap.save(&buffer, "PNG"))
        return {};
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
}
