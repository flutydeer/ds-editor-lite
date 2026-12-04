#pragma once

#include <TalcsWidgets/AudioFileDialog.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <lite/Support/ObjectContext.h>

namespace AudioFilePicker {
    // TALCS opens its own file, raw format and WavPack dialogs synchronously.
    // Apply the caller's modality before each of those dialogs is shown.
    class DialogScope final : public QObject {
    public:
        explicit DialogScope(WindowDialogs::Owner origin)
            : m_origin(origin), m_context(SingletonRegistry::current()) {
            qApp->installEventFilter(this);
        }

    protected:
        bool eventFilter(QObject *object, QEvent *event) override {
            if (event->type() == QEvent::Polish && SingletonRegistry::current() == m_context) {
                if (auto *dialog = qobject_cast<QDialog *>(object)) {
                    if (!dialog->parentWidget() && m_origin && !m_origin.widget()) {
                        dialog->setWindowModality(Qt::WindowModal);
                        WindowDialogs::setOwner(*dialog, m_origin);
                    }
                    for (auto *parent = dialog->parentWidget(); parent;
                         parent = parent->parentWidget()) {
                        if (parent == m_origin.widget()) {
                            dialog->setWindowModality(Qt::WindowModal);
                            break;
                        }
                    }
                }
            }
            return false;
        }

    private:
        WindowDialogs::Owner m_origin;
        SingletonRegistry::Context m_context;
    };

    inline talcs::AbstractAudioFormatIO *getOpenAudioFileIO(const talcs::FormatManager *formats,
                                                            QString &path, QVariant &data,
                                                            QString &entry, WindowDialogs::Owner parent,
                                                            const QString &caption,
                                                            const QString &directory) {
        const WindowDialogs::DialogExecution execution(parent.object());
        DialogScope scope(parent);
        return talcs::AudioFileDialog::getOpenAudioFileIO(formats, path, data, entry, parent.widget(),
                                                          caption, directory);
    }
}
