#pragma once

#include <QDir>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <optional>

class QQuickWindow;

namespace UiGallery {
    enum class Module {
        Workspace,
        Tracks,
        Notes,
        Lyrics,
        Mixing,
        Audio,
        Packages,
        Settings,
        Diagnostics
    };

    void requireCapture(bool success, const QString &message);

    class Gallery {
    public:
        enum class Capture { NativeWindow, WindowsVisibleFrame };

        explicit Gallery(const QString &outputDirectory);
        void addReference(Module module, const QString &title, const QString &name);
        void show(QQuickWindow &window, Module module, const QString &title);
        void take(QQuickWindow &window, Module module, const QString &title,
                  Capture capture = Capture::NativeWindow);
        void takeQuick(QQuickWindow &window, Module module, const QString &title,
                       std::optional<QRectF> sceneRect = std::nullopt);
        void addQuickFrame(const QImage &frame, Module module, const QString &title);
        void writeSheet() const;

    private:
        void captureWindow(QQuickWindow &window, Module module, const QString &title,
                           Capture capture, bool showWindow);
        QString imagePath(Module module, const QString &title) const;
        void addImage(Module module, const QString &title, const QString &path,
                      const QString &captureMethod, QJsonObject client = {});

        struct Entry {
            Module module;
            QString title;
            QString path;
            QString captureMethod;
            QSize sourceSize;
            QImage image;
            QJsonObject client;
        };

        QDir m_output;
        QList<Entry> m_entries;
    };
}
