#include "ClipEditorToolBarView.h"
#include "ClipEditorToolBarView_p.h"
#include "ClipEditorToolBarLayout.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/EditorViewController.h"
#include "Controller/TrackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Controls/SingerMenuActions.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickMenuActions.h"
#include "UI/Views/Common/EditorInputSurface.h"
#include "UI/Utils/QuantizeOptions.h"
#include "UI/Utils/SpeakerMixDisplayUtils.h"
#include "UI/Views/Common/EditorShortcutUtils.h"
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include "Utils/LanguageDisplayUtils.h"
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/Support/ObjectContext.h>
#include <lite/Support/SystemUtils.h>
#include <QGuiApplication>
#include <QCursor>
#include <QDialogButtonBox>
#include <QFontMetrics>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <algorithm>
#include <optional>
#include <utility>

using namespace ClipEditorGlobal;
using SpeakerMixModel::SpeakerMixData;

namespace {
    void registerClipToolBar() {
        qmlRegisterUncreatableMetaObject(ClipToolBar::staticMetaObject, "DsEditor.ClipTools", 1, 0,
                                         "ClipTools", "Clip toolbar controls");
    }
    Q_COREAPP_STARTUP_FUNCTION(registerClipToolBar)

    Automation::CommandContext commandContext(const Automation::CoreRuntime &runtime) {
        return {.expected = runtime.documentVersion(),
                .source = Automation::InvocationSource::TrustedGui};
    }

    QVariantMap controlPalette() {
        QVariantMap result;
        const auto *theme = ThemeManager::instance();
        for (const auto *key : {"surface.raised",
                                "surface.sunken",
                                "surface.panel",
                                "surface.popup",
                                "surface.input",
                                "text.primary",
                                "text.secondary",
                                "text.emphasis",
                                "icon.primary",
                                "icon.disabled",
                                "accent.default",
                                "accent.muted",
                                "selection.fill",
                                "selection.hoverFill",
                                "selection.text",
                                "selection.textFill",
                                "border.subtle",
                                "border.focus",
                                "control.fill.default",
                                "control.fill.hover",
                                "control.fill.pressed",
                                "control.fill.disabled",
                                "control.foreground.disabled",
                                "control.foreground.default",
                                "control.border.default",
                                "text.accent"})
            result.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
        result.insert("toolbarFill",
                      theme->semanticColor(theme->colorType() == ThemeManager::ThemeColorType::Light
                                               ? QStringLiteral("surface.sunken")
                                               : QStringLiteral("surface.raised")));
        result.insert("nameEditorFill",
                      theme->semanticColor(theme->colorType() == ThemeManager::ThemeColorType::Light
                                               ? QStringLiteral("surface.sunken")
                                               : QStringLiteral("surface.input")));
        return result;
    }
}

ClipEditorToolBarView::ClipEditorToolBarView(QObject *parent) : QObject(parent) {
    setObjectName(QStringLiteral("ClipEditorToolBarView"));
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    d = new ClipEditorToolBarViewPrivate(this);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/ClipEditorToolbar.qml")));
    m_content = qobject_cast<QQuickItem *>(component.createWithInitialProperties({
        {"commands", QVariant::fromValue(static_cast<QObject *>(d))},
        {"colors", controlPalette()},
        {"controlFont", QGuiApplication::font()},
    }));
    if (!m_content)
        qFatal("%s", qPrintable(component.errorString()));
    m_content->setParent(this);
    m_content->setObjectName(QStringLiteral("clipEditorToolbar"));
    m_content->setImplicitHeight(28);
    connect(m_content, &QQuickItem::windowChanged, this, [this] {
        m_content->setProperty("sceneOffset", quickRenderWindowOffset(*m_content));
        auto *window = EditorInputSurface(m_content).renderWindow();
        disconnect(m_screenChanged);
        if (window)
            m_screenChanged = connect(window, &QWindow::screenChanged, d,
                                      &ClipEditorToolBarViewPrivate::arrange);
        d->bindShortcuts(window);
        d->arrange();
    });
    connect(m_content, &QQuickItem::visibleChanged, this, [this] {
        if (!m_content->isVisible()) {
            d->finishEditing();
            d->closePopups();
        }
        d->updateShortcuts();
    });
    connect(m_content, &QQuickItem::enabledChanged, d, &ClipEditorToolBarViewPrivate::updateShortcuts);
    connect(m_content, &QQuickItem::widthChanged, d, &ClipEditorToolBarViewPrivate::arrange);
    connect(&engine, &EditorQmlEngine::languageChanged, d, &ClipEditorToolBarViewPrivate::retranslate);
    connect(qGuiApp, &QGuiApplication::layoutDirectionChanged, this, [this] {
        d->updateTheme();
        d->arrange();
    });
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this, [this] {
        d->updateTheme();
        d->arrange();
    });
    connect(d, &ClipEditorToolBarViewPrivate::modeChanged, this,
            [this] { emit editModeChanged(editMode()); });
    d->updateTheme();
    d->arrange();
}

ClipEditorToolBarView::~ClipEditorToolBarView() {
    d->closePopups();
    disconnect(m_content, nullptr, this, nullptr);
    disconnect(m_content, nullptr, d, nullptr);
    delete m_content;
    m_content = nullptr;
}

QQuickItem *ClipEditorToolBarView::quickContent() const {
    return m_content;
}

void ClipEditorToolBarView::attachQuickPresentation(QQuickItem *slot) {
    if (m_content->parentItem() == slot)
        return;
    d->finishEditing();
    d->closePopups();
    m_content->setParentItem(slot);
    d->arrange();
    d->updateShortcuts();
}

QSize ClipEditorToolBarView::sizeHint() const {
    return {d ? d->layout().value("fullWidth").toInt() : 0, 28};
}

QSize ClipEditorToolBarView::minimumSizeHint() const {
    return {d ? d->layout().value("minWidth").toInt() : 0, 28};
}

SingerMenuActions *ClipEditorToolBarView::singerActions() const {
    return d->singers();
}

void ClipEditorToolBarView::setDataContext(Clip *clip) {
    d->setClip(clip);
}

PianoRollEditMode ClipEditorToolBarView::editMode() const {
    return PianoRollEditMode(d->currentMode());
}

bool ClipEditorToolBarView::supportsEditMode(PianoRollEditMode mode) const {
    return mode >= Select && mode <= ModulatePitch;
}

bool ClipEditorToolBarView::setEditMode(PianoRollEditMode mode) {
    if (!supportsEditMode(mode))
        return false;
    d->setMode(mode);
    return true;
}

ClipEditorToolBarViewPrivate::ClipEditorToolBarViewPrivate(ClipEditorToolBarView *owner)
    : QObject(owner), q_ptr(owner), m_context(SingletonRegistry::current()),
      m_cbSinger(new SingerMenuActions(this)), m_hint(new ToolTipFilter(owner, 500)) {
    ObjectContext::bind(this);
    m_cbSinger->setShowInheritItem(true);
    bindShortcuts(nullptr);
    ObjectContext::connect(m_cbSinger, &SingerMenuActions::currentDataChanged, this,
                           [this] { onSingerEdited(); });
    ObjectContext::connect(m_cbSinger, &SingerMenuActions::itemsPopulated, this,
                           [this] { refreshSingerComboPresentation(); });
    ObjectContext::connect(packageManager, &PackageManager::packagesRefreshed, this, [this] {
        m_cbSinger->setItems(packageManager->installedPackages().successfulPackages);
    });
    ObjectContext::connect(appStatus, &AppStatus::moduleStatusChanged, this,
                           [this](AppStatus::ModuleType module, AppStatus::ModuleStatus) {
                               if (module == AppStatus::ModuleType::Package)
                                   retranslate();
                           });
    ObjectContext::connect(
        appOptions, &AppOptions::optionsChanged, this, [this](AppOptionsGlobal::Option option) {
            if (option == AppOptionsGlobal::General || option == AppOptionsGlobal::All)
                refreshSingerComboPresentation();
        });
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, this,
            &ClipEditorToolBarViewPrivate::quantizeChanged);
    connect(appStatus, &AppStatus::pianoRollQuantizeEnabledChanged, this,
            &ClipEditorToolBarViewPrivate::quantizeChanged);
    connect(appStatus, &AppStatus::pianoRollAutoPageTurnEnabledChanged, this,
            &ClipEditorToolBarViewPrivate::pageTurnChanged);
    connect(appStatus, &AppStatus::pianoRollAutoPageTurnAvailabilityChanged, this,
            &ClipEditorToolBarViewPrivate::pageTurnChanged);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ClipEditorToolBarViewPrivate::updateTheme);
    retranslate();
}

void ClipEditorToolBarViewPrivate::updateTheme() {
    const SingletonRegistry::Scope scope(m_context);
    if (auto *root = q_ptr->quickContent()) {
        root->setProperty("controlFont", QGuiApplication::font());
        root->setProperty("colors", controlPalette());
        root->setProperty("mirrored", QGuiApplication::layoutDirection() == Qt::RightToLeft);
#ifdef Q_OS_WIN
        root->setProperty("systemPopupBorder",
                          SystemUtils::isWindows11() && ThemeManager::instance()->colorType()!=ThemeManager::ThemeColorType::Light &&
                              QGuiApplication::platformName() == QStringLiteral("windows"));
#endif
    }
}

void ClipEditorToolBarViewPrivate::retranslate() {
    const SingletonRegistry::Scope scope(m_context);
    finishEditing();
    closePopups();
    if (appStatus->packageModuleStatus == AppStatus::ModuleStatus::Ready) {
        m_cbSinger->setLoadingText({});
        m_cbSinger->setItems(packageManager->installedPackages().successfulPackages);
    } else {
        m_cbSinger->setLoadingText(ClipEditorToolBarView::tr("(Scanning packages...)"));
    }
    emit languageChanged();
    refreshSingerComboPresentation();
}

QVariantList ClipEditorToolBarViewPrivate::controls() const {
    QVariantList controls;
    for (const auto &entry : ClipToolBar::entries()) {
        controls.append(QVariantMap{
            {"name",        QString::fromLatin1(entry.name)                                            },
            {"kind",        int(entry.control)                                                         },
            {"glyph",       QString::fromLatin1(entry.glyph)                                           },
            {"group",       entry.group                                                                },
            {"mode",        int(entry.mode)                                                            },
            {"title",       ClipEditorToolBarView::tr(entry.title)                                     },
            {"description",
             entry.description ? ClipEditorToolBarView::tr(entry.description) : QString()              },
            {"key",         entry.key == Qt::Key_unknown
                        ? QString()
                        : QKeySequence(entry.key).toString(QKeySequence::NativeText)}
        });
    }
    return controls;
}

QStringList ClipEditorToolBarViewPrivate::quantizes() const {
    auto names = QuantizeOptions::strings();
    names.prepend(ClipEditorToolBarView::tr("(No Quantize)"));
    return names;
}

int ClipEditorToolBarViewPrivate::quantizeIndex() const {
    const SingletonRegistry::Scope scope(m_context);
    return appStatus->pianoRollQuantizeEnabled
               ? 1 + QuantizeOptions::indexOf(appStatus->pianoRollQuantize)
               : 0;
}

void ClipEditorToolBarViewPrivate::chooseQuantize(int index) {
    const SingletonRegistry::Scope scope(m_context);
    if (m_singingClip && index >= 0 && index <= QuantizeOptions::values().size())
        editorViewController->setPianoRollQuantize(index ? QuantizeOptions::values().at(index - 1)
                                                         : int(appStatus->pianoRollQuantize),
                                                   index != 0);
}

bool ClipEditorToolBarViewPrivate::pageTurning() const {
    const SingletonRegistry::Scope scope(m_context);
    return appStatus->pianoRollAutoPageTurnEnabled;
}

bool ClipEditorToolBarViewPrivate::pageTurnAvailable() const {
    const SingletonRegistry::Scope scope(m_context);
    return appStatus->pianoRollAutoPageTurnAvailable;
}

QString ClipEditorToolBarViewPrivate::clipName() const {
    return m_clip ? m_clip->name() : QString();
}

QString ClipEditorToolBarViewPrivate::singerLabel() const {
    const auto result = m_cbSinger->currentText();
    return result.isEmpty() ? QCoreApplication::translate("TwoLevelComboBox", "Please select")
                            : result;
}

bool ClipEditorToolBarViewPrivate::singerAvailable() const {
    const SingletonRegistry::Scope scope(m_context);
    return m_singingClip && appStatus->packageModuleStatus == AppStatus::ModuleStatus::Ready;
}

void ClipEditorToolBarViewPrivate::arrange() {
    const QFontMetrics metrics(QGuiApplication::font());
    int widest = 0;
    for (const auto &name : quantizes())
        widest = std::max(widest, metrics.boundingRect(name).width());
    // The text reserve is 36, the side padding is 24 and the platform tool-button adds 3.
    const int singerWidth = 63 + metrics.size(Qt::TextSingleLine, singerLabel()).width();
    const int quantWidth = 54 + widest;
    const auto *root = q_ptr->quickContent();
    const auto display = root && root->window() ? root->window()->screen()
                                                : QGuiApplication::primaryScreen();
    const auto plan =
        ClipToolBar::arrange(root ? qRound(root->width()) : 0,
                             display ? display->availableGeometry().width() - 18 : 800,
                             QGuiApplication::layoutDirection() == Qt::RightToLeft,
                             m_clip, m_singingClip,
                             singerWidth, quantWidth);
    if (plan == m_layout)
        return;
    const auto old = m_layout.value("cells").toList(), next = plan.value("cells").toList();
    QSet<int> relocating;
    for (int i = 0; i < old.size() && i < next.size(); ++i) {
        const auto a = old[i].toMap(), b = next[i].toMap();
        if (a.value("overflow") != b.value("overflow") ||
            a.value("applicable") != b.value("applicable")) {
            const auto &entry = ClipToolBar::entries()[i];
            if (entry.control == ClipToolBar::Control::Name)
                finishEditing();
            relocating.insert(entry.group);
        }
    }
    for (int group : relocating)
        emit relocatingGroup(group);
    const bool hintsChanged = m_layout.value("minWidth") != plan.value("minWidth") ||
                              m_layout.value("fullWidth") != plan.value("fullWidth");
    m_layout = plan;
    emit layoutChanged();
    if (hintsChanged)
        emit q_ptr->sizeHintsChanged();
}

void ClipEditorToolBarViewPrivate::setClip(Clip *clip) {
    const SingletonRegistry::Scope scope(m_context);
    finishEditing();
    closePopups();
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    m_clip = clip;
    m_singingClip = qobject_cast<SingingClip *>(clip);
    if (clip) {
        connect(clip, &Clip::propertyChanged, this, [this] {
            finishEditing();
            emit clipNameChanged();
        });
        connect(clip, &QObject::destroyed, this, [this] { setClip(nullptr); });
    }
    if (m_singingClip)
        ObjectContext::connect(m_singingClip.data(), &SingingClip::voiceContextChanged, this,
                               [this] { refreshSingerComboPresentation(); });
    emit clipNameChanged();
    refreshSingerComboPresentation();
    updateShortcuts();
}

ClipEditorToolBarViewPrivate::~ClipEditorToolBarViewPrivate() {
    for (const auto &shortcut : std::as_const(m_shortcuts))
        delete shortcut.data();
}

void ClipEditorToolBarViewPrivate::bindShortcuts(QWindow *window) {
    for (const auto &shortcut : std::as_const(m_shortcuts))
        delete shortcut.data();
    m_shortcuts.clear();
    if (!window)
        return;
    for (const auto &entry : ClipToolBar::entries()) {
        if (entry.key == Qt::Key_unknown)
            continue;
        const auto activate = [this, mode = entry.mode] {
            if (m_singingClip)
                setMode(mode);
        };
        const QKeySequence key(entry.key);
        m_shortcuts.append(EditorShortcutUtils::addWindow(window, key, this, activate));
    }
    updateShortcuts();
}

void ClipEditorToolBarViewPrivate::updateShortcuts() {
    auto *root = q_ptr->quickContent();
    const bool available = root && root->window() && root->isVisible() && root->isEnabled() &&
                           m_singingClip;
    for (const auto &shortcut : std::as_const(m_shortcuts))
        if (shortcut)
            shortcut->setEnabled(available);
}

void ClipEditorToolBarViewPrivate::setMode(PianoRollEditMode mode) {
    if (mode != m_editMode) {
        m_editMode = mode;
        emit modeChanged();
    }
}

void ClipEditorToolBarViewPrivate::activate(int index) {
    const SingletonRegistry::Scope scope(m_context);
    const auto controls = ClipToolBar::entries();
    if (!m_singingClip || index < 0 || size_t(index) >= controls.size())
        return;
    const auto &entry = controls[index];
    if (entry.control == ClipToolBar::Control::Tool)
        setMode(entry.mode);
    else if (entry.control == ClipToolBar::Control::PageTurn)
        editorViewController->setPianoRollAutoPageTurn(!pageTurning());
}

QVariantList ClipEditorToolBarViewPrivate::singerEntries() {
    return quickMenuActions(*m_cbSinger->mainMenu());
}

void ClipEditorToolBarViewPrivate::showHint(QQuickItem *source, const QString &title,
                                           const QString &description, const QString &key) {
    if (!source)
        return;
    if (title.isEmpty()) {
        // A native leave can clear Quick hover while the pointer is still over the button.
        if (!source->isVisible() || !source->isEnabled()
            || !source->contains(source->mapFromGlobal(QCursor::pos()))) {
            cancelHint(source);
        }
        return;
    }
    m_hintSource = source;
    m_hint->setHovered(false);
    m_hint->setTitle(title);
    m_hint->setShortcutKey(key);
    m_hint->setMessage(description.isEmpty() ? QStringList{} : QStringList{description});
    m_hint->setHovered(true, source);
}

void ClipEditorToolBarViewPrivate::cancelHint(QQuickItem *source) {
    // Quick can deliver the new button's enter before the old button's leave.
    if (source == m_hintSource) {
        m_hintSource.clear();
        m_hint->setHovered(false);
    }
}

qreal ClipEditorToolBarViewPrivate::overflowPopupOffset(QQuickItem *anchor, qreal height,
                                                       qreal margin) const {
    const auto *window = EditorInputSurface(anchor).renderWindow();
    const auto *screen = window ? window->screen() : nullptr;
    if (!screen)
        return anchor->height();
    const auto available = screen->availableGeometry();
    const auto top = anchor->mapToGlobal(QPointF()).y();
    const auto below = available.bottom() + 1 - (top + anchor->height()) - margin;
    const auto above = top - available.top() - margin;
    return below < height && above > below ? -height : anchor->height();
}

void ClipEditorToolBarViewPrivate::ownPopup(QQuickItem *content) {
    auto *popup = content ? content->window() : nullptr;
    if (!popup || (q_ptr->quickContent() && popup == q_ptr->quickContent()->window()))
        return;
    const SingletonRegistry::Scope scope(m_context);
    ObjectContext::bind(popup);
    connect(popup, &QWindow::visibleChanged, this,
            &ClipEditorToolBarViewPrivate::restorePopupFocus, Qt::UniqueConnection);
#ifdef Q_OS_WIN
    const auto *theme = ThemeManager::instance();
    if (QGuiApplication::platformName() == QStringLiteral("windows") && SystemUtils::isWindows11()
        && theme->colorType() != ThemeManager::ThemeColorType::Light) {
        const auto color = theme->semanticColor(QStringLiteral("surface.popup"));
        if (color.alpha() == 255) {
            popup->setColor(color);
            if (!popup->handle()) {
                auto format=popup->format();
                format.setAlphaBufferSize(0);
                popup->setFormat(format);
            }
        }
    }
#endif
    if (popup->isVisible()) {
        WindowFrameUtils::applyPopupEffects(*popup);
        if (!popup->isActive())
            popup->requestActivate();
    }
}

void ClipEditorToolBarViewPrivate::restorePopupFocus(bool visible) {
    if (visible)
        return;
    const QPointer<QWindow> popup(qobject_cast<QWindow *>(sender()));
    // Another toolbar popup can open from the same click that closed this one.
    QTimer::singleShot(0, this, [popup] {
        if (!popup || popup->isVisible() || QGuiApplication::focusWindow() != popup)
            return;
        auto *owner = popup->transientParent();
        if (!owner || !owner->isVisible())
            return;
        const auto windows = QGuiApplication::topLevelWindows();
        const bool anotherPopupIsOpen = std::ranges::any_of(windows, [owner](const QWindow *window) {
            return window->type() == Qt::Popup && window->transientParent() == owner &&
                   window->isVisible();
        });
        if (!anotherPopupIsOpen)
            owner->requestActivate();
    });
}

void ClipEditorToolBarViewPrivate::finishEditing() {
    if (m_editor && m_editor->isEditing())
        m_editor->submit();
}

void ClipEditorToolBarViewPrivate::closePopups() {
    m_hintSource.clear();
    m_hint->setHovered(false);
    emit closeRequested();
}

void ClipEditorToolBarViewPrivate::rename(QQuickItem *item, bool leftRounded, bool rightRounded) {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_clip || !item)
        return;
    if (m_fieldHost != item || !m_editor) {
        finishEditing();
        delete m_editor.data();
        m_fieldHost = item;
        m_editor = new QuickInlineTextEdit(item);
        connect(m_editor, &QuickInlineTextEdit::editCancelled, this, [this] { m_edited.clear(); });
        ObjectContext::connect(m_editor.data(), &QuickInlineTextEdit::textSubmitted, this,
                               [this](const QString &text) {
                                   const auto edited = m_edited;
                                   m_edited.clear();
                                   if (!edited || edited->name() == text)
                                       return;
                                   Clip::ClipCommonProperties properties(*edited);
                                   properties.name = text;
                                   trackController->onClipPropertyChanged(properties);
                               });
    }
    const auto palette = controlPalette();
    QuickInlineTextEdit::Style style{palette.value("text.primary").value<QColor>(),
                                     palette.value("nameEditorFill").value<QColor>(),
                                     palette.value("border.focus").value<QColor>(),
                                     palette.value("selection.textFill").value<QColor>(),
                                     palette.value("selection.text").value<QColor>()};
    style.horizontalPadding = 8;
    style.radius = leftRounded ? 4 : 0;
    style.rightRadius = rightRounded ? 4 : 0;
    style.accessibleName = ClipEditorToolBarView::tr("Clip Name");
    m_edited = m_clip;
    if (!m_editor->showAt(item->boundingRect(), m_clip->name(), QGuiApplication::font(), style))
        m_edited.clear();
}

template <typename Dialog>
void ClipEditorToolBarViewPrivate::closeWhenClipChanges(Dialog &dialog) {
    const auto target = m_singingClip;
    connect(this, &QObject::destroyed, &dialog, &QObject::deleteLater);
    connect(this, &ClipEditorToolBarViewPrivate::singerChanged, &dialog, [this, &dialog, target] {
        if (dialog.isVisible() && (!target || target != m_singingClip))
            dialog.reject();
    });
}

void ClipEditorToolBarViewPrivate::confirmLanguageRepair(
    const SingerInfo &targetSinger, std::function<void(Automation::LanguageRepair)> apply) {
    if (!m_singingClip)
        return;

    QList<Note *> notes;
    for (const auto note : m_singingClip->notes())
        notes.append(note);
    const auto targetLanguage = LanguageCompatibility::fallbackLanguage(targetSinger);
    const auto impact = LanguageCompatibility::repairImpact(notes, targetSinger);
    if (impact.isEmpty()) {
        apply(Automation::LanguageRepair::None);
        refreshSingerComboPresentation();
        return;
    }

    QStringList lines;
    if (impact.conflictedNotes > 0) {
        QStringList conflictLanguages;
        for (const auto &language : impact.conflictLanguages)
            conflictLanguages.append(LanguageDisplayUtils::displayName(language));
        lines.append(tr("%L1 note(s) declare %2, which the new singer cannot convert.")
                         .arg(impact.conflictedNotes)
                         .arg(conflictLanguages.join(tr(", "))));
    }
    if (impact.clearedPronunciations > 0) {
        lines.append(tr("Keeping languages clears the edited pronunciation of %L1 note(s).")
                         .arg(impact.clearedPronunciations));
    }
    if (!targetLanguage.isEmpty()) {
        if (impact.clearedPronunciationsWithRepair > 0) {
            lines.append(tr("Repairing clears the edited pronunciation of %L1 note(s).")
                             .arg(impact.clearedPronunciationsWithRepair));
        }
        lines.append(tr("Repairing redeclares the affected notes as %1 so they can be sung again.")
                         .arg(LanguageDisplayUtils::displayName(targetLanguage)));
    }

    auto *dialog = new MessageDialog(tr("Change Singer"), lines.join(u'\n'),
                                      EditorInputSurface(q_ptr->quickContent()).renderWindow());
    constexpr int keep = 1;
    constexpr int repair = 2;
    dialog->setProjectModal();
    dialog->addButton(tr("Cancel"), 0, QDialogButtonBox::RejectRole);
    dialog->addButton(tr("Keep Languages"), keep, QDialogButtonBox::AcceptRole);
    if (!targetLanguage.isEmpty())
        dialog->addAccentButton(
            tr("Repair to %1").arg(LanguageDisplayUtils::displayName(targetLanguage)), repair,
            QDialogButtonBox::AcceptRole);
    closeWhenClipChanges(*dialog);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    connect(dialog, &QObject::destroyed, this,
            &ClipEditorToolBarViewPrivate::refreshSingerComboPresentation);
    auto chosen = [this, target = m_singingClip, apply = std::move(apply)](int choice) {
        if (!target || target != m_singingClip || (choice != keep && choice != repair))
            return;
        const SingletonRegistry::Scope scope(m_context);
        apply(choice == repair ? Automation::LanguageRepair::MapUnsupportedToDefault
                               : Automation::LanguageRepair::None);
    };
    connect(dialog, &MessageDialog::buttonChosen, this, std::move(chosen),
            Qt::SingleShotConnection);
    // Cocoa sheets use a native run loop. Showing the window lets the menu's release finish.
    dialog->show();
    dialog->requestActivate();
}

void ClipEditorToolBarViewPrivate::onSingerEdited() {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_singingClip)
        return;

    const bool inherit = m_cbSinger->isInheritSelected();
    const auto clipId = Automation::ClipId(m_singingClip->id());
    const auto targetSpeaker = m_cbSinger->currentSpeaker();
    const auto targetSinger =
        inherit ? m_singingClip->trackSingerInfo() : m_cbSinger->currentSinger();
    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    // The confirmation describes the current revision, so the command keeps
    // targeting it: a document change while the dialog is open fails instead of
    // clearing pronunciations the user never saw counted.
    const auto context = runtime ? commandContext(*runtime) : Automation::CommandContext{};
    auto apply = [runtime, context, clipId, inherit, targetSinger, targetSpeaker](
                     Automation::LanguageRepair repair) {
        if (!runtime)
            return;
        if (inherit)
            runtime->parameters().useTrackVoiceContext(context, clipId, repair);
        else
            runtime->parameters().selectClipSingleSpeaker(context, clipId, targetSinger,
                                                          targetSpeaker, repair);
    };
    confirmLanguageRepair(targetSinger, std::move(apply));
}

void ClipEditorToolBarViewPrivate::refreshSingerComboPresentation() {
    const SingletonRegistry::Scope scope(m_context);
    if (m_singingClip) {
        const auto &singer = m_singingClip->singerInfo();
        m_cbSinger->setCurrentData(singer, m_singingClip->speakerInfo(),
                                   m_singingClip->usesTrackVoiceContext());
        const auto text =
            SpeakerMixDisplayUtils::comboDisplayText(singer, m_singingClip->speakerMixData());
        if (text.isEmpty())
            m_cbSinger->clearDisplayTextOverride();
        else
            m_cbSinger->setDisplayTextOverride(text);
        populatePresetMenus();
    }
    emit singerChanged();
    arrange();
}

void ClipEditorToolBarViewPrivate::populatePresetMenus() {
    if (!m_cbSinger)
        return;

    m_cbSinger->clearInjectedActions();
    const auto sourcePreset =
        m_singingClip ? SpeakerMixPresetStore::sourcePresetForData(m_singingClip->singerInfo(),
                                                                   m_singingClip->speakerMixData())
                      : std::optional<SpeakerMixPreset>();
    QAction *checkedPresetAction = nullptr;
    const auto packages = packageManager->installedPackages().successfulPackages;
    for (const auto &package : packages) {
        for (const auto &singerInfo : package.singers()) {
            if (singerInfo.speakers().size() < 2 || !m_cbSinger->groupMenuForSinger(singerInfo))
                continue;

            m_cbSinger->addInjectedSeparatorToSinger(singerInfo);
            const auto presets = SpeakerMixPresetStore::presetsForSinger(singerInfo);
            for (const auto &preset : presets) {
                const auto action = m_cbSinger->addInjectedActionToSinger(singerInfo, preset.name);
                if (!action)
                    continue;
                if (sourcePreset && preset.id == sourcePreset->id)
                    checkedPresetAction = action;
                connect(action, &QAction::triggered, this,
                        [this, presetId = preset.id] { onPresetApplied(presetId); });
            }

            m_cbSinger->addInjectedSeparatorToSinger(singerInfo);
            if (const auto action = m_cbSinger->addInjectedActionToSinger(
                    singerInfo, tr("Manage mix presets..."))) {
                connect(action, &QAction::triggered, this,
                        [this, singerInfo] { onManagePresetsAction(singerInfo); });
            }
        }
    }
    m_cbSinger->setCheckedInjectedAction(checkedPresetAction);
}

void ClipEditorToolBarViewPrivate::onPresetApplied(const QString &presetId) {
    const SingletonRegistry::Scope scope(m_context);
    if (!m_singingClip)
        return;

    const auto preset = SpeakerMixPresetStore::findPreset(presetId);
    if (!preset)
        return;
    const auto singerInfo = packageManager->findSingerByIdentifier(preset->singerIdentifier());
    if (singerInfo.isEmpty())
        return;

    const auto data = SpeakerMixPresetStore::speakerMixDataFromPreset(*preset, singerInfo);
    if (SpeakerMixModel::isSpeakerMixDataSingle(data)) {
        Toast::show(tr("Preset speakers are unavailable"));
        return;
    }

    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    if (!runtime)
        return;
    const auto context = commandContext(*runtime);
    const auto clipId = Automation::ClipId(m_singingClip->id());
    confirmLanguageRepair(singerInfo, [runtime, context, clipId, singerInfo, data](
                                           Automation::LanguageRepair repair) {
        if (runtime)
            runtime->parameters().applyClipSpeakerMix(context, clipId, singerInfo,
                                                      data.sources.first().speaker, data, repair);
    });
}

void ClipEditorToolBarViewPrivate::onManagePresetsAction(const SingerInfo &singerInfo) {
    const SingletonRegistry::Scope scope(m_context);
    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    if (!m_singingClip || singerInfo.speakers().size() < 2 || !runtime)
        return;

    const auto context = commandContext(*runtime);
    const QPointer<SingingClip> clip = m_singingClip;
    const auto clipId = Automation::ClipId(clip->id());
    auto *parent = EditorInputSurface(q_ptr->quickContent()).renderWindow();

    const auto initialData = clip->singerInfo().identifier() == singerInfo.identifier()
                                 ? clip->speakerMixData()
                                 : SpeakerMixData();
    auto *dialog = new SpeakerMixDialog(singerInfo, initialData, parent);
    dialog->setProjectModal();
    closeWhenClipChanges(*dialog);
    auto finished = [this, dialog, clip, clipId, singerInfo, context, runtime](int result) {
        const SingletonRegistry::Scope scope(m_context);
        if (result == QuickFormDialog::Accepted && runtime && clip && m_singingClip == clip) {
            const auto data = dialog->speakerMixData();
            if (!SpeakerMixModel::isSpeakerMixDataSingle(data)) {
                confirmLanguageRepair(singerInfo, [runtime, context, clipId, singerInfo, data](
                                                       Automation::LanguageRepair repair) {
                    if (runtime)
                        runtime->parameters().applyClipSpeakerMix(context, clipId, singerInfo,
                                                                  data.sources.first().speaker,
                                                                  data, repair);
                });
                return;
            }
        }
        refreshSingerComboPresentation();
    };
    connect(dialog, &QuickFormDialog::finished, this, std::move(finished), Qt::SingleShotConnection);
    connect(dialog, &QuickFormDialog::finished, dialog, &QObject::deleteLater);
    dialog->show();
    dialog->requestActivate();
}
