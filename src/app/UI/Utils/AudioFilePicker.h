#pragma once

#include <lite/GUI/Utils/WindowOwner.h>

class QString;
class QVariant;

namespace talcs {
    class AbstractAudioFormatIO;
    class FormatManager;
}

namespace AudioFilePicker {
    talcs::AbstractAudioFormatIO *getOpenAudioFileIO(const talcs::FormatManager *formats,
                                                    QString &path, QVariant &data, QString &entry,
                                                    WindowDialogs::Owner owner,
                                                    const QString &caption,
                                                    const QString &directory);
}
