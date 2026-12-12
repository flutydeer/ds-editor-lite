#include "WindowDialogs.h"

#include <QGuiApplication>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFileInfo>
#include <QPalette>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QtGui/private/qguiapplication_p.h>
#include <qpa/qplatformdialoghelper.h>
#include <qpa/qplatformtheme.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>

#include <optional>
#include <utility>

static void initializePickerResources() {
    Q_INIT_RESOURCE(lite_gui_file_picker);
}

namespace WindowDialogs {
    namespace {
        struct PickerColors {
            Q_GADGET
            Q_PROPERTY(QColor window MEMBER window)
            Q_PROPERTY(QColor base MEMBER base)
            Q_PROPERTY(QColor raised MEMBER raised)
            Q_PROPERTY(QColor button MEMBER button)
            Q_PROPERTY(QColor text MEMBER text)
            Q_PROPERTY(QColor secondaryText MEMBER secondaryText)
            Q_PROPERTY(QColor disabledText MEMBER disabledText)
            Q_PROPERTY(QColor border MEMBER border)
            Q_PROPERTY(QColor shadow MEMBER shadow)
            Q_PROPERTY(QColor selectionFill MEMBER selectionFill)
        public:
            QColor window;
            QColor base;
            QColor raised;
            QColor button;
            QColor text;
            QColor secondaryText;
            QColor disabledText;
            QColor border;
            QColor shadow;
            QColor selectionFill;
        };

        PickerColors pickerColors() {
            const auto *theme = ThemeManager::instance();
            const auto palette = QGuiApplication::palette();
            const auto color = [&](ThemeToken token, QPalette::ColorRole role,
                                   QPalette::ColorGroup group = QPalette::Active) {
                return theme->semanticColor(token, palette.color(group, role));
            };
            return {
                .window = color(ThemeToken::SurfaceWindow, QPalette::Window),
                .base = color(ThemeToken::SurfacePanel, QPalette::Base),
                .raised = color(ThemeToken::SurfaceRaised, QPalette::Light),
                .button = color(ThemeToken::ControlFillDefault, QPalette::Button),
                .text = color(ThemeToken::TextPrimary, QPalette::Text),
                .secondaryText = color(ThemeToken::TextSecondary, QPalette::PlaceholderText),
                .disabledText = color(ThemeToken::ControlForegroundDisabled, QPalette::Text, QPalette::Disabled),
                .border = color(ThemeToken::BorderDefault, QPalette::Mid),
                .shadow = color(ThemeToken::ShadowPopup, QPalette::Shadow),
                .selectionFill = color(ThemeToken::SelectionFill, QPalette::Highlight),
            };
        }

        class FilePicker final : public QObject {
            Q_OBJECT
            Q_PROPERTY(PickerColors colors READ colors NOTIFY colorsChanged)
            Q_PROPERTY(QObject *fileForm MEMBER m_fileForm NOTIFY fileFormChanged)
        public:
            FilePicker(Owner owner, QFileDialogOptions::FileMode mode, QString title,
                       const QString &start, const QString &filter, Qt::WindowModality modality)
                : m_owner(owner), m_owned(bool(owner)), m_context(ObjectContext::of(owner)),
                  m_mode(mode), m_title(std::move(title)), m_modality(modality),
                  m_filters(filter.split(QStringLiteral(";;"), Qt::SkipEmptyParts)) {
                if (!m_context)
                    m_context = SingletonRegistry::current();
                m_execution.emplace(owner);
                if (m_owner)
                    connect(m_owner, &QObject::destroyed, this, [this] { finish({}); });
                if (mode == QFileDialogOptions::AnyFile) {
                    const auto pattern = QPlatformFileDialogHelper::cleanFilterList(m_filters.value(0)).value(0);
                    if (pattern.startsWith(QStringLiteral("*.")))
                        m_suffix = pattern.mid(2);
                }

                const QFileInfo path(start);
                if (!start.isEmpty()) {
                    if (path.isDir())
                        m_folder = QUrl::fromLocalFile(path.absoluteFilePath());
                    else if ((mode == QFileDialogOptions::Directory || mode == QFileDialogOptions::AnyFile ||
                              path.isFile()) &&
                             QFileInfo(path.absolutePath()).isDir()) {
                        m_folder = QUrl::fromLocalFile(path.absolutePath());
                        if (mode != QFileDialogOptions::Directory)
                            m_file = QUrl::fromLocalFile(path.absoluteFilePath());
                    } else {
                        const auto documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
                        m_folder = QUrl::fromLocalFile(QFileInfo(documents).isDir() ? documents : QDir::homePath());
                    }
                }
            }

            void open() {
                m_hadFocus = m_owner && QGuiApplication::focusWindow() == m_owner;
                QWindow *owner = m_owner && m_owner->isVisible() ? m_owner.data() : nullptr;
                const auto modality = owner ? m_modality : Qt::ApplicationModal;
                if (openNative(owner, modality))
                    return;

                static const bool resourcesReady = [] { initializePickerResources(); return true; }();
                Q_UNUSED(resourcesReady);
                m_engine = std::make_unique<QQmlEngine>();
                const bool multiple = m_mode == QFileDialogOptions::ExistingFiles;
                QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
                // The standard Quick dialog reparents its content and directory model to this window.
                m_host = std::make_unique<QQuickWindow>();
                m_host->setObjectName(QStringLiteral("filePicker"));
                m_host->setFlags(Qt::Dialog);
                m_host->setTitle(m_title);
                m_host->setTransientParent(owner);
                m_host->setModality(modality);
                position(*m_host);
                m_host->installEventFilter(this);
                QVariantMap properties{{"title", m_title},
                                       {"browser", QVariant::fromValue(this)},
                                       {"parentWindow", QVariant::fromValue(m_host.get())},
                                       {"modality", QVariant::fromValue(modality)}};
                if (!m_folder.isEmpty())
                    properties.insert("currentFolder", m_folder);
                if (m_mode != QFileDialogOptions::Directory) {
                    properties.insert("saving", m_mode == QFileDialogOptions::AnyFile);
                    properties.insert("multiple", multiple);
                    properties.insert("nameFilters", m_filters);
                    if (!m_file.isEmpty())
                        properties.insert("initialFile", m_file);
                }
                const auto name = m_mode == QFileDialogOptions::Directory ? QStringLiteral("FolderPicker")
                                                                         : QStringLiteral("FilePicker");
                QQmlComponent component(m_engine.get(), QUrl(QStringLiteral("qrc:/lite/gui/%1.qml").arg(name)),
                                        QQmlComponent::PreferSynchronous);
                m_dialog.reset(component.createWithInitialProperties(properties));
                if (!m_dialog) {
                    qWarning().noquote() << component.errorString();
                    finish({});
                    return;
                }
                connect(ThemeManager::instance(), &ThemeManager::themeChanged,
                        this, &FilePicker::colorsChanged);
                emit openRequested();
                if (m_done)
                    return;
                if (m_mode != QFileDialogOptions::Directory) {
                    for (auto *child : m_host->children()) {
                        if (child->inherits("QQuickFileDialogImpl")) {
                            m_fileForm = child;
                            emit fileFormChanged();
                            break;
                        }
                    }
                }
                m_host->show();
                m_host->requestActivate();
            }

            FileSelection takeSelection() {
                m_execution.reset();
                return m_owned && !m_owner ? FileSelection{} : std::move(m_selection);
            }
            SingletonRegistry::Context context() const { return m_context; }
            bool done() const { return m_done; }

            Q_INVOKABLE QString localPath(const QUrl &url) const {
                return QDir::toNativeSeparators(url.toLocalFile());
            }
            Q_INVOKABLE QString fileName(const QUrl &url) const { return url.fileName(); }
            Q_INVOKABLE QUrl fileInFolder(const QUrl &folder, const QString &name) const {
                if (name.isEmpty())
                    return {};
                const auto path = QDir(folder.toLocalFile()).absoluteFilePath(QDir::fromNativeSeparators(name));
                return QUrl::fromLocalFile(QDir::cleanPath(path));
            }
            Q_INVOKABLE QUrl saveDestination(const QUrl &folder, const QUrl &file,
                                             const QString &name) const {
                // Qt's filename field prefixes the current folder even when an absolute path
                // is pasted. The address bar and list already supply the chosen URL.
                const bool fromNameField = !name.isEmpty() && file.scheme() == folder.scheme() &&
                                           file.path() == folder.path() + u'/' + name;
                auto url = fileInFolder(folder, fromNameField ? name : file.toLocalFile());
                if (!url.isEmpty() && !m_suffix.isEmpty() && !url.fileName().contains(u'.') &&
                    !QFileInfo(url.toLocalFile()).isDir())
                    url.setPath(url.path() + u'.' + m_suffix);
                return url;
            }
            Q_INVOKABLE bool directory(const QUrl &url) const { return QFileInfo(url.toLocalFile()).isDir(); }
            Q_INVOKABLE bool existingFile(const QUrl &url) const { return QFileInfo(url.toLocalFile()).isFile(); }
            Q_INVOKABLE void cancel() { finish({}); }
            Q_INVOKABLE void selectFiles(const QList<QUrl> &urls, int filterIndex) {
                finish(urls, filterIndex);
            }

        signals:
            void openRequested();
            void rejectRequested();
            void fileFormChanged();
            void colorsChanged();
            void finished();

        private:
            bool eventFilter(QObject *watched, QEvent *event) override {
                // QWindow delivers Hide after updating the native modal session.
                if (watched == m_host.get() && event->type() == QEvent::Hide)
                    finish({});
                return QObject::eventFilter(watched, event);
            }

            bool openNative(QWindow *owner, Qt::WindowModality modality) {
                auto *theme = QGuiApplicationPrivate::platformTheme();
                if (QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs) ||
                    !theme || !theme->usePlatformNativeDialog(QPlatformTheme::FileDialog))
                    return false;
                m_native.reset(static_cast<QPlatformFileDialogHelper *>(
                    theme->createPlatformDialogHelper(QPlatformTheme::FileDialog)));
                if (!m_native)
                    return false;
                auto options = QFileDialogOptions::create();
                options->setWindowTitle(m_title);
                options->setFileMode(m_mode);
                options->setAcceptMode(m_mode == QFileDialogOptions::AnyFile
                    ? QFileDialogOptions::AcceptSave : QFileDialogOptions::AcceptOpen);
                options->setOption(QFileDialogOptions::ShowDirsOnly, m_mode == QFileDialogOptions::Directory);
                options->setSupportedSchemes({QStringLiteral("file")});
                options->setNameFilters(m_filters);
                options->setDefaultSuffix(m_suffix);
                options->setInitiallySelectedNameFilter(m_filters.value(0));
                options->setInitialDirectory(m_folder);
                if (!m_file.isEmpty())
                    options->setInitiallySelectedFiles({m_file});
                m_native->setOptions(options);
                if (!m_filters.isEmpty())
                    m_native->selectNameFilter(m_filters.first());
                if (!m_file.isEmpty())
                    m_native->selectFile(m_file);
                else if (!m_folder.isEmpty())
                    m_native->setDirectory(m_folder);
                connect(m_native.get(), &QPlatformDialogHelper::accept, this, [this] {
                    finish(m_native->selectedFiles(), m_filters.indexOf(m_native->selectedNameFilter()));
                });
                connect(m_native.get(), &QPlatformDialogHelper::reject, this, [this] { finish({}); });
                if (!m_native->show(Qt::Dialog, modality, owner)) {
                    m_native.reset();
                    return false;
                }
#ifdef Q_OS_MACOS
                // AppKit defers application-modal panels until exec(). Sheets open in show().
                if (modality == Qt::ApplicationModal)
                    QTimer::singleShot(1, Qt::PreciseTimer, this, [this] {
                        if (!m_done)
                            m_native->exec();
                    });
#endif
                return true;
            }

            void position(QQuickWindow &window) const {
                if (m_owner)
                    window.setScreen(m_owner->screen());
                const auto area = window.screen()->availableGeometry();
                QRect geometry({}, QSize(640, 448));
                geometry.moveCenter(area.center());
                geometry.moveTopLeft({qMax(geometry.left(), area.left()),
                                      qMax(geometry.top(), area.top())});
                window.setGeometry(geometry);
                centerOnOwner(window);
            }

            void finish(const QList<QUrl> &urls, qsizetype filter = 0) {
                if (std::exchange(m_done, true))
                    return;
                for (const auto &url : urls) {
                    const auto path = url.toLocalFile();
                    const QFileInfo file(path);
                    if (path.isEmpty() || (m_mode == QFileDialogOptions::Directory && !file.isDir()) ||
                        ((m_mode == QFileDialogOptions::ExistingFile || m_mode == QFileDialogOptions::ExistingFiles)
                         && !file.isFile())) {
                        m_selection.paths.clear();
                        break;
                    }
                    m_selection.paths.append(file.absoluteFilePath());
                }
                m_selection.nameFilter = m_filters.value(filter < 0 ? 0 : filter);
                if (m_native)
                    m_native->hide();
                if (m_dialog)
                    emit rejectRequested();
                if (m_host)
                    m_host->hide();
                if (m_selection.paths.isEmpty())
                    m_execution.reset();
                const auto *focus = QGuiApplication::focusWindow();
                if (m_owner && m_owner->isVisible() && !blockingWindow(*m_owner) &&
                    QGuiApplication::applicationState() == Qt::ApplicationActive &&
                    ((!focus && m_hadFocus) || (focus && !focus->isVisible() &&
                      m_owner->isAncestorOf(focus, QWindow::IncludeTransients))))
                    m_owner->requestActivate();
                emit finished();
            }

            QPointer<QWindow> m_owner;
            bool m_owned;
            SingletonRegistry::Context m_context;
            std::optional<DialogExecution> m_execution;
            QFileDialogOptions::FileMode m_mode;
            QString m_title;
            Qt::WindowModality m_modality;
            QStringList m_filters;
            QString m_suffix;
            QUrl m_folder;
            QUrl m_file;
            std::unique_ptr<QPlatformFileDialogHelper> m_native;
            std::unique_ptr<QQmlEngine> m_engine;
            std::unique_ptr<QQuickWindow> m_host;
            PickerColors colors() const { return pickerColors(); }
            QObject *m_fileForm = nullptr;
            std::unique_ptr<QObject> m_dialog;
            FileSelection m_selection;
            bool m_hadFocus = false;
            bool m_done = false;
        };

        QObject *pickerLifetime() {
            // A queued selection may outlive the event loop. Release any remaining Quick
            // windows before QGuiApplication tears down its window system.
            static std::unique_ptr<QObject> owner;
            if (!owner) {
                owner = std::make_unique<QObject>();
                qAddPostRoutine([] { owner.reset(); });
            }
            return owner.get();
        }

        void openPicker(FilePicker *picker, std::function<void(const FileSelection &)> callback) {
            picker->setParent(pickerLifetime());
            QObject::connect(picker, &FilePicker::finished, picker, [picker, callback = std::move(callback)] {
                const SingletonRegistry::Scope scope(picker->context());
                const auto selection = picker->takeSelection();
                picker->deleteLater();
                callback(selection);
            }, Qt::QueuedConnection);
            picker->open();
        }
    }

    void chooseFiles(Owner parent, FileMode mode, const QString &caption, const QString &dir,
                     const QString &filter, std::function<void(const FileSelection &)> finished) {
        const auto fileMode = mode == FileMode::SaveFile ? QFileDialogOptions::AnyFile :
            mode == FileMode::OpenFiles ? QFileDialogOptions::ExistingFiles : QFileDialogOptions::ExistingFile;
        openPicker(new FilePicker(parent, fileMode, caption, dir, filter, Qt::WindowModal),
                   std::move(finished));
    }

    QString getSaveFileName(Owner parent, const QString &caption, const QString &dir,
                            const QString &filter, Qt::WindowModality modality) {
        // Document close and application termination require a decision before returning.
        FilePicker picker(parent, QFileDialogOptions::AnyFile, caption, dir, filter, modality);
        QEventLoop loop;
        QObject::connect(&picker, &FilePicker::finished, &loop, &QEventLoop::quit);
        picker.open();
        if (!picker.done())
            loop.exec(QEventLoop::DialogExec);
        return picker.takeSelection().paths.value(0);
    }

    void chooseDirectory(Owner parent, const QString &caption, const QString &dir,
                         std::function<void(const QString &)> selected) {
        openPicker(new FilePicker(parent ? parent : defaultOwner(), QFileDialogOptions::Directory,
                                  caption, dir, {}, Qt::WindowModal),
                   [selected = std::move(selected)](const FileSelection &result) {
                       if (!result.paths.isEmpty())
                           selected(result.paths.first());
                   });
    }
}

#include "WindowFilePicker.moc"
