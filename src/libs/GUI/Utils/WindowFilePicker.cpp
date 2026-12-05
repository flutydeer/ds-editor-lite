#include "WindowDialogs.h"

#include <QGuiApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QPalette>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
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
        QVariantMap pickerColors() {
            const auto *theme = ThemeManager::instance();
            const auto palette = QGuiApplication::palette();
            const auto color = [&](const char *token, QPalette::ColorRole role,
                                   QPalette::ColorGroup group = QPalette::Active) {
                const auto value = theme->semanticColor(QString::fromLatin1(token));
                return value.isValid() ? value : palette.color(group, role);
            };
            return {{"window", color("surface.window", QPalette::Window)},
                    {"base", color("surface.panel", QPalette::Base)},
                    {"raised", color("surface.raised", QPalette::Light)},
                    {"button", color("control.fill.default", QPalette::Button)},
                    {"text", color("text.primary", QPalette::Text)},
                    {"secondaryText", color("text.secondary", QPalette::PlaceholderText)},
                    {"disabledText", color("control.foreground.disabled", QPalette::Text, QPalette::Disabled)},
                    {"border", color("border.default", QPalette::Mid)},
                    {"shadow", color("shadow.popup", QPalette::Shadow)},
                    {"selectionFill", color("selection.fill", QPalette::Highlight)}};
        }

        class FilePicker final : public QObject {
            Q_OBJECT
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

                const QFileInfo path(start);
                if (!start.isEmpty()) {
                    if (path.isDir())
                        m_folder = QUrl::fromLocalFile(path.absoluteFilePath());
                    else if ((path.isFile() || mode == QFileDialogOptions::AnyFile) &&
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
                if (openNative(owner))
                    return;

                static const bool resourcesReady = [] { initializePickerResources(); return true; }();
                Q_UNUSED(resourcesReady);
                m_engine = std::make_unique<QQmlEngine>();
                const bool multiple = m_mode == QFileDialogOptions::ExistingFiles;
                QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
                const auto modality = owner ? m_modality : Qt::ApplicationModal;
                // The standard Quick dialog reparents its content and directory model to this window.
                m_host = std::make_unique<QQuickWindow>();
                m_host->setObjectName(QStringLiteral("filePicker"));
                m_host->setFlags(Qt::Dialog);
                m_host->setTitle(m_title);
                m_host->setTransientParent(owner);
                m_host->setModality(modality);
                position(*m_host);
                connect(m_host.get(), &QWindow::visibleChanged, this, [this](bool visible) {
                    if (!visible)
                        finish({});
                });
                QVariantMap properties{{"title", m_title}, {"fallbackColors", pickerColors()},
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
                connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
                    m_dialog->setProperty("fallbackColors", pickerColors());
                });
                QMetaObject::invokeMethod(m_dialog.get(), "open");
                if (!m_dialog->property("visible").toBool()) {
                    finish({});
                    return;
                }
                if (multiple) {
                    // Qt 6's fallback tracks only the current row (QTBUG-92585).
                    auto *list = m_host->findChild<QQuickItem *>(QStringLiteral("fileDialogListView"));
                    m_dialog->setProperty("fileListView", QVariant::fromValue(list));
                }
                m_host->show();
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
            Q_INVOKABLE bool existingFile(const QUrl &url) const { return QFileInfo(url.toLocalFile()).isFile(); }
            Q_INVOKABLE void cancel() { finish({}); }
            Q_INVOKABLE void selectFiles(const QList<QUrl> &urls) {
                finish(urls, m_mode == QFileDialogOptions::Directory
                                 ? 0 : m_dialog->property("filterIndex").toInt());
            }

        signals:
            void finished();

        private:
            bool openNative(QWindow *owner) {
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
                if (!m_native->show(Qt::Dialog, m_modality, owner)) {
                    m_native.reset();
                    return false;
                }
#ifdef Q_OS_MACOS
                // AppKit defers application-modal panels until exec(). Sheets open in show().
                if (m_modality == Qt::ApplicationModal)
                    QTimer::singleShot(0, this, [this] { if (!m_done) m_native->exec(); });
#endif
                return true;
            }

            void position(QQuickWindow &window) const {
                if (m_owner)
                    window.setScreen(m_owner->screen());
                const auto area = window.screen()->availableGeometry();
                QRect geometry({}, QSize(640, 448).boundedTo(area.size()));
                geometry.moveCenter(area.center());
                window.setGeometry(geometry);
                centerOnOwner(window);
            }

            void finish(const QList<QUrl> &urls, qsizetype filter = 0) {
                if (std::exchange(m_done, true))
                    return;
                for (const auto &url : urls) {
                    const auto path = url.toLocalFile();
                    if (path.isEmpty() || (m_mode == QFileDialogOptions::Directory && !QFileInfo(path).isDir()) ||
                        ((m_mode == QFileDialogOptions::ExistingFile || m_mode == QFileDialogOptions::ExistingFiles)
                         && !QFileInfo(path).isFile())) {
                        m_selection.paths.clear();
                        break;
                    }
                    m_selection.paths.append(QDir::cleanPath(path));
                }
                m_selection.nameFilter = m_filters.value(filter < 0 ? 0 : filter);
                if (m_native)
                    m_native->hide();
                if (m_host && m_dialog && m_dialog->property("visible").toBool())
                    QMetaObject::invokeMethod(m_dialog.get(), "reject");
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
            QUrl m_folder;
            QUrl m_file;
            std::unique_ptr<QPlatformFileDialogHelper> m_native;
            std::unique_ptr<QQmlEngine> m_engine;
            std::unique_ptr<QQuickWindow> m_host;
            std::unique_ptr<QObject> m_dialog;
            FileSelection m_selection;
            bool m_hadFocus = false;
            bool m_done = false;
        };

        void openPicker(FilePicker *picker, std::function<void(const FileSelection &)> callback) {
            picker->setParent(qGuiApp);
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
        QObject::connect(&picker, &FilePicker::finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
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
