#include "AudioFilePicker.h"
#include "Modules/Import/AudioFilePreparer.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>
#include <TalcsFormat/FormatEntry.h>
#include <TalcsFormat/FormatManager.h>
#include <TalcsWidgets/StandardFormatEntry.h>

#include <QApplication>
#include <QDialog>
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
                if ((event->type() != QEvent::Polish && event->type() != QEvent::Show) ||
                    !m_owner || SingletonRegistry::current() != m_context)
                    return false;
                auto *dialog = qobject_cast<QDialog *>(object);
                if (!dialog || dialog->parentWidget())
                    return false;
                if (event->type() == QEvent::Polish) {
                    auto *theme = ThemeManager::instance();
                    dialog->setStyleSheet(theme->styleSheet());
                    connect(theme, &ThemeManager::themeChanged, dialog,
                            [theme, dialog] { dialog->setStyleSheet(theme->styleSheet()); });
                    ObjectContext::bind(dialog);
                    dialog->setScreen(m_owner->screen());
                    dialog->setWindowModality(Qt::WindowModal);
                    dialog->winId();
                    dialog->windowHandle()->setTransientParent(m_owner);
                    connect(m_owner, &QObject::destroyed, dialog, &QDialog::reject);
                } else if (dialog->windowHandle() && !dialog->testAttribute(Qt::WA_Moved)) {
                    WindowDialogs::centerOnOwner(*dialog->windowHandle());
                }
                return false;
            }

        private:
            WindowDialogs::Owner m_owner;
            SingletonRegistry::Context m_context;
        };

        Selection probe(const talcs::FormatManager &formats, WindowDialogs::Owner owner,
                        const QString &path, bool raw) {
            const WindowDialogs::DialogExecution execution(owner);
            FormatDialogScope dialogScope(owner);
            Selection result{path, {}, {}};
            QVariant data;
            const auto openFormat = [&](talcs::FormatEntry &format) {
                result.io.reset(format.getFormatOpen(path, data, nullptr));
                if (result.io)
                    result.workspace = AudioFilePreparer::makeWorkspace(
                        data, QString::fromLatin1(format.metaObject()->className()));
            };
            if (raw) {
                talcs::StandardFormatEntry format;
                data = QVariantMap{{"raw", true}};
                openFormat(format);
                return result;
            }
            auto entries = formats.entries();
            const auto suffix = QFileInfo(path).suffix();
            if (auto *hinted = suffix.isEmpty() ? nullptr : formats.hintFromExtension(suffix)) {
                entries.removeOne(hinted);
                entries.prepend(hinted);
            }
            for (auto *format : entries) {
                openFormat(*format);
                if (result.io || !owner)
                    break;
            }
            return result;
        }
    }

    void open(const talcs::FormatManager *formats, WindowDialogs::Owner owner, const QString &caption,
              const QString &directory, std::function<void(Selection)> selected) {
        QStringList patterns;
        for (const auto &extension : formats->extensionHints())
            patterns.append(QStringLiteral("*.%1").arg(extension));
        const auto supported = QCoreApplication::translate("talcs::AudioFileDialog",
                                                            "All Supported Files (%1)")
                                   .arg(patterns.join(u' '));
        const auto raw = QCoreApplication::translate("talcs::AudioFileDialog", "As Raw Data (*)");
        const auto all = QCoreApplication::translate("talcs::AudioFileDialog", "All Files (*)");
        const auto filters = QStringList{supported} + formats->filters() + QStringList{raw, all};

        WindowDialogs::chooseFiles(owner, WindowDialogs::FileMode::OpenFile, caption, directory,
            filters.join(";;"), [formats, owner, raw, selected = std::move(selected)](const auto &choice) {
                if (choice.paths.isEmpty() || !owner)
                    return;
                const bool asRaw = choice.nameFilter == raw;
                auto result = probe(*formats, owner, choice.paths.first(), asRaw);
                if (owner && (!asRaw || result.io))
                    selected(std::move(result));
            });
    }
}
