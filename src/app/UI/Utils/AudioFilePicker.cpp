#include "AudioFilePicker.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/Support/ObjectContext.h>
#include <TalcsFormat/FormatEntry.h>
#include <TalcsFormat/FormatManager.h>
#include <TalcsWidgets/StandardFormatEntry.h>

#include <QApplication>
#include <QEvent>
#include <QFileInfo>

namespace AudioFilePicker {
    namespace {
        // Format entries may synchronously ask for raw data settings or a WavPack correction file.
        class FormatDialogScope final : public QObject {
        public:
            explicit FormatDialogScope(WindowDialogs::Owner owner)
                : m_owner(owner), m_context(SingletonRegistry::current()) {
                qApp->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject *object, QEvent *event) override {
                if (event->type() != QEvent::Polish || SingletonRegistry::current() != m_context)
                    return false;
                auto *dialog = qobject_cast<QDialog *>(object);
                if (!dialog)
                    return false;
                auto *owner = m_owner.widget();
                if (!owner && m_owner && !dialog->parentWidget()) {
                    dialog->setWindowModality(Qt::WindowModal);
                    WindowDialogs::setOwner(*dialog, m_owner);
                }
                for (auto *parent = dialog->parentWidget(); parent; parent = parent->parentWidget()) {
                    if (parent == owner) {
                        dialog->setWindowModality(Qt::WindowModal);
                        break;
                    }
                }
                return false;
            }

        private:
            WindowDialogs::Owner m_owner;
            SingletonRegistry::Context m_context;
        };
    }

    talcs::AbstractAudioFormatIO *getOpenAudioFileIO(const talcs::FormatManager *formats,
                                                   QString &path, QVariant &data, QString &entry,
                                                   WindowDialogs::Owner owner, const QString &caption,
                                                   const QString &directory) {
        QStringList patterns;
        for (const auto &extension : formats->extensionHints())
            patterns.append(QStringLiteral("*.%1").arg(extension));
        const auto supported = QCoreApplication::translate("talcs::AudioFileDialog",
                                                            "All Supported Files (%1)")
                                   .arg(patterns.join(u' '));
        const auto raw = QCoreApplication::translate("talcs::AudioFileDialog", "As Raw Data (*)");
        const auto all = QCoreApplication::translate("talcs::AudioFileDialog", "All Files (*)");
        const auto filters = QStringList{supported} + formats->filters() + QStringList{raw, all};

        QString selectedFilter;
        const bool hadOwner = bool(owner);
        {
            QFileDialog picker(owner.widget(), caption, directory, filters.join(";;"));
            picker.setFileMode(QFileDialog::ExistingFile);
            picker.setWindowModality(owner ? Qt::WindowModal : Qt::ApplicationModal);
            // The platform picker resolves its parent before any QWidget polish event.
            WindowDialogs::setOwner(picker, owner);
            if (WindowDialogs::exec(picker) != QDialog::Accepted || (hadOwner && !owner)) {
                path.clear();
                return nullptr;
            }
            path = picker.selectedFiles().value(0);
            selectedFilter = picker.selectedNameFilter();
        }
        if (path.isEmpty())
            return nullptr;

        const WindowDialogs::DialogExecution execution(owner.object());
        FormatDialogScope dialogScope(owner);
        const auto openFormat = [&](talcs::FormatEntry &format) {
            auto *io = format.getFormatOpen(path, data, owner.widget());
            if (io)
                entry = QString::fromLatin1(format.metaObject()->className());
            return io;
        };
        if (selectedFilter == raw) {
            talcs::StandardFormatEntry format;
            data = QVariantMap{{"raw", true}};
            return openFormat(format);
        }

        auto entries = formats->entries();
        const auto suffix = QFileInfo(path).suffix();
        if (auto *hinted = suffix.isEmpty() ? nullptr : formats->hintFromExtension(suffix)) {
            entries.removeOne(hinted);
            entries.prepend(hinted);
        }
        for (auto *format : entries) {
            if (auto *io = openFormat(*format))
                return io;
        }
        return nullptr;
    }
}
