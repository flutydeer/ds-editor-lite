#ifndef JSONUTILS_H
#define JSONUTILS_H

#include "Log.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSaveFile>

class JsonUtils {
public:
    enum class ReadResult { Success, ReadError, InvalidJson };
    static ReadResult readObject(const QString &filename, QJsonObject &jsonObj);
    static bool load(const QString &filename, QJsonObject &jsonObj);
    static bool save(const QString &filename, const QJsonObject &jsonObj);
    static bool save(QSaveFile &file, const QJsonObject &jsonObj);

    template <typename T>
    static QJsonArray serializeList(const QList<T> &list) {
        QJsonArray arr;
        for (const auto &item : list)
            arr.append(item.serialize());
        return arr;
    }

    template <typename T>
    static void deserializeList(const QJsonArray &arr, QList<T> &list) {
        list.clear();
        for (const auto &v : arr) {
            T obj;
            obj.deserialize(v.toObject());
            list.append(std::move(obj));
        }
    }

    template <typename T>
    static QJsonArray serializeListToJson(const QList<T> &list) {
        QJsonArray arr;
        for (const auto &item : list)
            arr.append(item.toJson());
        return arr;
    }

    template <typename T>
    static QList<T> deserializeListFromJson(const QJsonArray &arr) {
        QList<T> list;
        for (const auto &v : arr)
            list.append(T::fromJson(v.toObject()));
        return list;
    }

    template <typename T>
    static QJsonArray serializePrimitiveList(const QList<T> &list) {
        QJsonArray arr;
        for (const auto &v : list)
            arr.append(v);
        return arr;
    }

    template <typename T>
    static QList<T> deserializePrimitiveList(const QJsonArray &arr) {
        QList<T> list;
        for (const auto &v : arr)
            list.append(v.toVariant().value<T>());
        return list;
    }

    static QJsonArray serializeStringList(const QStringList &list);
    static QStringList deserializeStringList(const QJsonArray &arr);
};

inline JsonUtils::ReadResult JsonUtils::readObject(const QString &filename, QJsonObject &jsonObj) {
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly)) {
        Log::e("JsonUtils", "Failed to open file for reading: " + filename);
        return ReadResult::ReadError;
    }
    const auto data = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        Log::e("JsonUtils", "Failed to read file: " + filename);
        return ReadResult::ReadError;
    }
    QJsonParseError error;
    const auto json = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError) {
        Log::e(
            "JsonUtils",
            QString("Failed to parse JSON file: %1 error: %2").arg(filename, error.errorString()));
        return ReadResult::InvalidJson;
    }
    if (!json.isObject()) {
        Log::e("JsonUtils", "JSON is not an object: " + filename);
        return ReadResult::InvalidJson;
    }
    jsonObj = json.object();
    return ReadResult::Success;
}

inline bool JsonUtils::load(const QString &filename, QJsonObject &jsonObj) {
    return readObject(filename, jsonObj) == ReadResult::Success;
}

inline bool JsonUtils::save(const QString &filename, const QJsonObject &jsonObj) {
    QSaveFile file(filename);
    return save(file, jsonObj);
}

inline bool JsonUtils::save(QSaveFile &file, const QJsonObject &jsonObj) {
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        Log::e("JsonUtils", "Failed to open file for writing: " + file.fileName());
        return false;
    }
    const auto data = QJsonDocument(jsonObj).toJson();
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        Log::e("JsonUtils", "Incomplete JSON write: " + file.fileName());
        return false;
    }
    if (!file.commit()) {
        Log::e("JsonUtils", "Failed to commit JSON file: " + file.fileName());
        return false;
    }
    return true;
}

inline QJsonArray JsonUtils::serializeStringList(const QStringList &list) {
    return QJsonArray::fromStringList(list);
}

inline QStringList JsonUtils::deserializeStringList(const QJsonArray &arr) {
    QStringList list;
    for (const auto &v : arr)
        list.append(v.toString());
    return list;
}

#endif // JSONUTILS_H
