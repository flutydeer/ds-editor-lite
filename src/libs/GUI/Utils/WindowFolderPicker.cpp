#include "WindowDialogs.h"

#include <QApplication>
#include <QEvent>
#include <QFileInfo>
#include <QMetaProperty>
#include <QPalette>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickView>
#include <QScreen>
#include <QVariantMap>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>

#include <optional>
#include <utility>

static void initializeFolderPickerResource() {
    static const bool initialized = [] {
        Q_INIT_RESOURCE(lite_gui_folder_picker);
        return true;
    }();
    Q_UNUSED(initialized);
}

namespace WindowDialogs {
    namespace {
        QUrl initialFolder(const QString &directory) {
            if (directory.isEmpty())
                return {};
            const QFileInfo path(directory);
            if (path.isDir())
                return QUrl::fromLocalFile(path.absoluteFilePath());
            const auto parent = path.absolutePath();
            return QFileInfo(parent).isDir() ? QUrl::fromLocalFile(parent) : QUrl{};
        }

        QVariantMap folderPickerColors() {
            const auto *theme = ThemeManager::instance();
            const auto palette = QGuiApplication::palette();
            const auto color = [&](const char *token, QPalette::ColorRole role,
                                   QPalette::ColorGroup group = QPalette::Active) {
                const auto value = theme->semanticColor(QString::fromLatin1(token));
                return value.isValid() ? value : palette.color(group, role);
            };
            return {{QStringLiteral("window"), color("surface.window", QPalette::Window)},
                    {QStringLiteral("base"), color("surface.panel", QPalette::Base)},
                    {QStringLiteral("raised"), color("surface.raised", QPalette::Light)},
                    {QStringLiteral("button"), color("control.fill.default", QPalette::Button)},
                    {QStringLiteral("text"), color("text.primary", QPalette::Text)},
                    {QStringLiteral("secondaryText"),
                     color("text.secondary", QPalette::PlaceholderText)},
                    {QStringLiteral("disabledText"),
                     color("control.foreground.disabled", QPalette::Text, QPalette::Disabled)},
                    {QStringLiteral("border"), color("border.default", QPalette::Mid)},
                    {QStringLiteral("shadow"), color("shadow.popup", QPalette::Shadow)},
                    {QStringLiteral("selectionFill"), color("selection.fill", QPalette::Highlight)}};
        }

        class FolderPopupPalette final : public QObject {
        public:
            FolderPopupPalette(QQuickWindow *owner, const QString &title, QObject &dialog)
                : m_owner(owner), m_title(title), m_dialog(dialog) {
                if (m_owner)
                    qApp->installEventFilter(this);
            }

            ~FolderPopupPalette() override {
                qApp->removeEventFilter(this);
            }

        private:
            bool eventFilter(QObject *watched, QEvent *event) override {
                if (event->type() != QEvent::Show)
                    return false;
                auto *window = qobject_cast<QQuickWindow *>(watched);
                // The Quick fallback presents a transient owned by the requesting window.
                if (window && window->type() == Qt::Dialog && window->transientParent() == m_owner &&
                    window->title() == m_title) {
                    m_dialog.setProperty("fallbackWindow", QVariant::fromValue(window));
                    qApp->removeEventFilter(this);
                }
                return false;
            }

            const QQuickWindow *m_owner;
            const QString &m_title;
            QObject &m_dialog;
        };

        class FolderPicker final : public QObject {
        public:
            FolderPicker(Owner owner, std::function<void(const QString &)> selected)
                : QObject(qApp), m_context(ObjectContext::of(owner.object())),
                  m_selected(std::move(selected)) {
                if (!m_context)
                    m_context = SingletonRegistry::current();
                const SingletonRegistry::Scope scope(m_context);
                m_execution.emplace(owner.object());
                if (auto *widget = owner.widget(); widget && !owner.window())
                    widget->window()->winId();
                m_ownerWindow = owner.window();
                if (owner && owner.object() != m_ownerWindow.data())
                    connect(owner.object(), &QObject::destroyed, this, &FolderPicker::cancel);
                if (m_ownerWindow)
                    connect(m_ownerWindow, &QObject::destroyed, this, &FolderPicker::cancel);
                connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
                    if (m_dialog)
                        m_dialog->setProperty("fallbackColors", folderPickerColors());
                });
            }

            void open(const QString &title, const QString &directory) {
                initializeFolderPickerResource();
                auto *view = qobject_cast<QQuickView *>(m_ownerWindow.data());
                auto *engine = view ? view->engine() : qmlEngine(m_ownerWindow.data());
                if (!engine) {
                    m_engine = std::make_unique<QQmlEngine>();
                    engine = m_engine.get();
                }
                const auto start = initialFolder(directory);
                auto *owner = m_ownerWindow.data();
                if (owner && !owner->isVisible())
                    owner = nullptr;
                m_ownerHadFocus = owner && QGuiApplication::focusWindow() == owner;
                // Cocoa presents a window-modal panel asynchronously, including when it has no parent.
                if ((qobject_cast<QQuickWindow *>(owner) ||
                     !QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs)) &&
                    openDialog(*engine, owner, title, start, Qt::WindowModal, false))
                    return;

                // The Quick fallback needs a scene when the requester has a QWidget or no window.
                m_host = std::make_unique<QQuickWindow>();
                m_host->setFlags(Qt::Dialog);
                m_host->setTitle(title);
                m_host->setTransientParent(owner);
                const auto modality = owner ? Qt::WindowModal : Qt::ApplicationModal;
                m_host->setModality(modality);
                if (owner)
                    m_host->setScreen(owner->screen());
                const auto area = m_host->screen()->availableGeometry();
                QRect geometry({}, QSize(640, 448).boundedTo(area.size()));
                geometry.moveCenter(area.center());
                m_host->setGeometry(geometry);
                centerOnOwner(*m_host);
                connect(m_host.get(), &QWindow::visibleChanged, this, [this](bool visible) {
                    if (!visible)
                        finish();
                });
                if (openDialog(*engine, m_host.get(), title, start, modality, true))
                    m_host->show();
                else
                    finish();
            }

        private:
            bool openDialog(QQmlEngine &engine, QWindow *parent, const QString &title,
                            const QUrl &start, Qt::WindowModality modality, bool embedded) {
                const auto source = QUrl(QStringLiteral("qrc:/lite/gui/FolderPicker.qml"));
                QQmlComponent component(&engine, source, QQmlComponent::PreferSynchronous);
                m_dialog.reset(component.createWithInitialProperties(
                    {{QStringLiteral("parentWindow"), QVariant::fromValue(parent)},
                     {QStringLiteral("title"), title},
                     {QStringLiteral("currentFolder"), start},
                     {QStringLiteral("modality"), QVariant::fromValue(modality)},
                     {QStringLiteral("embedded"), embedded},
                     {QStringLiteral("fallbackColors"), folderPickerColors()},
                     {QStringLiteral("fallbackWindow"),
                      QVariant::fromValue(embedded ? parent : nullptr)}}));
                if (!m_dialog) {
                    qWarning("Could not create the folder picker: %s",
                             qPrintable(component.errorString()));
                    return false;
                }
                const auto *metaObject = m_dialog->metaObject();
                const auto visibility = metaObject->property(metaObject->indexOfProperty("visible"));
                QMetaObject::connect(m_dialog.get(), visibility.notifySignal(), this, [this] {
                    if (m_dialog->property("visible").toBool())
                        return;
                    const auto accepted = m_dialog->property("result").toInt() == QDialog::Accepted;
                    const auto path = accepted
                                          ? m_dialog->property("selectedFolder").toUrl().toLocalFile()
                                          : QString();
                    // Read the selection before Qt can release its backend. Deliver after it closes.
                    QMetaObject::invokeMethod(
                        this, [this, path] { finish(path); }, Qt::QueuedConnection);
                });
                // Apply the palette before the direct Quick popup submits its first frame.
                FolderPopupPalette popup(embedded ? nullptr : qobject_cast<QQuickWindow *>(parent),
                                         title, *m_dialog);
                QMetaObject::invokeMethod(m_dialog.get(), "open");
                return m_dialog->property("visible").toBool();
            }

            void cancel() {
                m_selected = {};
                finish();
            }

            void restoreOwnerFocus() const {
                auto *owner = m_ownerWindow.data();
                if (!owner || !owner->isVisible() || blockingWindow(*owner) ||
                    QGuiApplication::applicationState() != Qt::ApplicationActive)
                    return;
                const auto *focused = QGuiApplication::focusWindow();
                const bool heldByClosedChild = focused && !focused->isVisible() &&
                    owner->isAncestorOf(focused, QWindow::IncludeTransients);
                if (heldByClosedChild || (!focused && m_ownerHadFocus))
                    owner->requestActivate();
            }

            void finish(const QString &path = {}) {
                if (std::exchange(m_finished, true))
                    return;
                // A directly hosted Quick backend ends with its owner window.
                if ((m_ownerWindow || m_host) && m_dialog && m_dialog->property("visible").toBool())
                    QMetaObject::invokeMethod(m_dialog.get(), "reject");
                if (m_host)
                    m_host->hide();
                m_execution.reset();
                restoreOwnerFocus();
                deleteLater();
                if (m_selected && QFileInfo(path).isDir()) {
                    const SingletonRegistry::Scope scope(m_context);
                    const auto selected = std::move(m_selected);
                    selected(path);
                }
            }

            SingletonRegistry::Context m_context;
            std::function<void(const QString &)> m_selected;
            std::optional<DialogExecution> m_execution;
            QPointer<QWindow> m_ownerWindow;
            std::unique_ptr<QQmlEngine> m_engine;
            std::unique_ptr<QQuickWindow> m_host;
            std::unique_ptr<QObject> m_dialog;
            bool m_ownerHadFocus = false;
            bool m_finished = false;
        };
    }

    void chooseDirectory(Owner parent, const QString &caption, const QString &dir,
                         std::function<void(const QString &)> selected) {
        if (!parent)
            parent = defaultOwner();
        (new FolderPicker(parent, std::move(selected)))->open(caption, dir);
    }
}
