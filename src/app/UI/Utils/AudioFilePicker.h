#pragma once

#include <lite/GUI/Utils/WindowOwner.h>
#include <TalcsFormat/AbstractAudioFormatIO.h>
#include <QJsonObject>
#include <functional>
#include <memory>

namespace talcs {
    class FormatManager;
}

namespace AudioFilePicker {
    struct Selection {
        QString path;
        QJsonObject workspace;
        std::unique_ptr<talcs::AbstractAudioFormatIO> io;
    };
    void open(const talcs::FormatManager *formats, WindowDialogs::Owner owner,
              const QString &caption, const QString &directory, std::function<void(Selection)> selected);
}
