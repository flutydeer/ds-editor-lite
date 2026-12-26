#include "MainMenuView.h"
#include "AppContext.h"
#include "UI/Window/DocumentWindowManager.h"
#include <lite/GUI/Utils/WindowDialogs.h>

#include "MainMenuView_p.h"
#include "Controller/AppController.h"
#include "Controller/EditorViewController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Modules/Import/DocumentImportController.h"
#include "Modules/ProjectFormats/IProjectFormatHandler.h"
#include "Modules/ProjectFormats/ProjectFormatRegistry.h"
#include "Controller/ClipController.h"
#include "Global/ControllerGlobal.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Model/AppStatus/AppStatus.h"

#include <QClipboard>
#include <QAction>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QMimeData>
#include <QShortcut>
#include "Modules/Extractors/MidiExtractController.h"
#include "Modules/Extractors/PitchExtractController.h"
#include <lite/History/HistoryManager.h>
#include "Controller/UndoRedoController.h"
#include <lite/GUI/Controls/Toast.h>
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "UI/Dialogs/Note/QuantizeDialog.h"
#include "UI/Window/MainWindow.h"
#include "Global/AppOptionsGlobal.h"
#include "UI/Dialogs/PackageManager/PackageManagerDialog.h"
#include <lite/GUI/Utils/IconUtils.h>
#include "UI/Dialogs/Help/AboutDialog.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/EditorShortcutUtils.h"
#include "Utils/AppLogDirectory.h"
#include "Utils/AppDumpDirectory.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <utility>

#include "UI/Utils/QuickMenu.h"

void MainMenuViewPrivate::newOrOpen(const QStringList &paths) {
    Q_Q(MainMenuView);
    if (m_mainWindow) {
        m_mainWindow->newOrOpenProject(q->commandWindow(), paths);
    } else if (auto *windows = DocumentWindowManager::instance();
               windows && !windows->terminating()) {
        if (paths.isEmpty())
            windows->createDocument();
        else
            windows->open(paths);
    }
}

void MainMenuViewPrivate::onOpen() {
    Q_Q(MainMenuView);
    // Build the Open filter from the registry (canOpen handlers) so newly
    // registered formats appear automatically.
    QStringList allPatterns;
    QStringList namedFilters;
    for (const auto *handler : projectFormatRegistry->handlers()) {
        if (!handler->descriptor().canOpen)
            continue;
        QStringList patterns;
        for (const auto &ext : handler->descriptor().extensions)
            patterns.append(QStringLiteral("*.%1").arg(ext));
        allPatterns.append(patterns);
        // Skip the bridge handler: its 30+ extensions would make an
        // unreadable named filter (they are all covered by All Supported Files).
        if (handler->descriptor().id == QStringLiteral("libresvip"))
            continue;
        namedFilters.append(QStringLiteral("%1 (%2)").arg(handler->descriptor().displayName,
                                                          patterns.join(QLatin1Char(' '))));
    }
    auto filter =
        MainMenuView::tr("All Supported Files (%1)").arg(allPatterns.join(QLatin1Char(' ')));
    if (!namedFilters.isEmpty())
        filter += QStringLiteral(";;") + namedFilters.join(QStringLiteral(";;"));
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    WindowDialogs::chooseFiles(m_mainWindow ? q->commandWindow() : nullptr,
        WindowDialogs::FileMode::OpenFiles, tr("Open"), lastDir, filter,
        [this, menu = QPointer(q)](const WindowDialogs::FileSelection &selection) {
            if (menu && !selection.paths.isEmpty())
                newOrOpen(selection.paths);
        });
}

void MainMenuViewPrivate::onOpenRecentProject(const QString &filePath) {
    if (!QFile::exists(filePath)) {
        documentWorkflowController->removeRecentProjectFile(filePath);
        Toast::show(tr("File does not exist: %1").arg(filePath));
        return;
    }
    newOrOpen({filePath});
}

void MainMenuViewPrivate::onClearRecentProjects() {
    documentWorkflowController->clearRecentProjectFiles();
}

void MainMenuViewPrivate::refreshRecentProjectsMenu(bool retranslate) {
    if (!menuRecentProjects)
        return;

    const auto files = documentWorkflowController->recentProjectFiles();
    if (!retranslate && !menuRecentProjects->isEmpty() && files == m_recentFiles)
        return;
    m_recentFiles = files;
    menuRecentProjects->clear();
    if (files.isEmpty()) {
        const auto actionEmpty = menuRecentProjects->addAction(tr("(No Recent Projects)"));
        actionEmpty->setEnabled(false);
        menuRecentProjects->addSeparator();
        actionClearRecentProjects->setEnabled(false);
        menuRecentProjects->addAction(actionClearRecentProjects);
        return;
    }

    const auto count = std::min(files.size(), qsizetype{10});
    for (qsizetype i = 0; i < count; ++i) {
        const auto filePath = files.at(i);
        const auto text =
            tr("&%L1 %2").arg(static_cast<int>(i + 1)).arg(QFileInfo(filePath).fileName());
        const auto action = menuRecentProjects->addAction(text);
        action->setData(filePath);
        action->setToolTip(filePath);
        action->setStatusTip(filePath);
        connect(action, &QAction::triggered, this,
                [this, filePath] { onOpenRecentProject(filePath); });
    }
    menuRecentProjects->addSeparator();
    actionClearRecentProjects->setEnabled(true);
    menuRecentProjects->addAction(actionClearRecentProjects);
}

void MainMenuViewPrivate::onImportMidiFile() {
    Q_Q(MainMenuView);
    m_mainWindow->prepareDocumentWorkflow(q->commandWindow());
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    WindowDialogs::chooseFiles(q->commandWindow(), WindowDialogs::FileMode::OpenFiles,
        tr("Select MIDI Files"), lastDir, tr("MIDI File (*.mid *.midi)"),
        [](const WindowDialogs::FileSelection &selection) {
            if (selection.paths.size() == 1)
                documentWorkflowController->requestImport(selection.paths.first());
            else if (!selection.paths.isEmpty())
                documentImportController->requestImport(selection.paths);
        });
}

void MainMenuViewPrivate::onImportDspxFile() {
    Q_Q(MainMenuView);
    m_mainWindow->prepareDocumentWorkflow(q->commandWindow());
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    WindowDialogs::chooseFiles(q->commandWindow(), WindowDialogs::FileMode::OpenFile,
        tr("Select DiffScope Project File"), lastDir, tr("DiffScope Project File (*.dspx)"),
        [](const WindowDialogs::FileSelection &selection) {
            if (!selection.paths.isEmpty())
                documentWorkflowController->requestImport(selection.paths.first());
        });
}

void MainMenuViewPrivate::onImportLibreSVIPFile() {
    Q_Q(MainMenuView);
    m_mainWindow->prepareDocumentWorkflow(q->commandWindow());
    // Collect the bridge-layer extensions from the registry so the dialog
    // stays in sync with LibreSVIPFormatHandler::descriptor().
    QStringList patterns;
    for (const auto *handler : projectFormatRegistry->handlers()) {
        if (handler->descriptor().id != QStringLiteral("libresvip"))
            continue;
        for (const auto &ext : handler->descriptor().extensions)
            patterns.append(QStringLiteral("*.%1").arg(ext));
    }
    if (patterns.isEmpty())
        return;
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    WindowDialogs::chooseFiles(q->commandWindow(), WindowDialogs::FileMode::OpenFile,
        tr("Select Project File"), lastDir, tr("Singing Project Files (%1)").arg(patterns.join(u' ')),
        [](const WindowDialogs::FileSelection &selection) {
            if (!selection.paths.isEmpty())
                documentWorkflowController->requestImport(selection.paths.first());
        });
}

void MainMenuViewPrivate::onExportMidiFile() {
    Q_Q(MainMenuView);
    const auto lastDir = documentWorkflowController->lastProjectFolder();
    WindowDialogs::chooseFiles(q->commandWindow(), WindowDialogs::FileMode::SaveFile,
        tr("Save as MIDI File"), lastDir, tr("MIDI File (*.mid *.midi)"),
        [](const WindowDialogs::FileSelection &selection) {
            if (!selection.paths.isEmpty())
                appController->exportMidiFile(selection.paths.first());
        });
}

void MainMenuViewPrivate::onExportAudioFile() {
    Q_Q(MainMenuView);
    AudioExportDialog::openForOwner(AudioExportDialog::Variant::Simple, q->commandWindow());
}

void MainMenuViewPrivate::onExportAudioAdvancedFile() {
    Q_Q(MainMenuView);
    AudioExportDialog::openForOwner(AudioExportDialog::Variant::Advanced, q->commandWindow());
}

void MainMenuViewPrivate::onUndoRedoChanged(bool canUndo, const QString &undoName, bool canRedo,
                                            const QString &redoName) {
    Q_Q(MainMenuView);
    m_undoName = undoName;
    m_redoName = redoName;
    actionUndo->setEnabled(canUndo);
    actionUndo->setText(tr("&Undo") + " " + undoName);
    actionRedo->setEnabled(canRedo);
    actionRedo->setText(tr("&Redo") + " " + redoName);
}

void MainMenuViewPrivate::onActiveEditTargetChanged(const EditorInteraction::Target target) {
    if (m_editTarget == target)
        return;

    if (m_editTarget == EditorInteraction::Target::PianoRoll)
        exitClipEditorState();
    else if (m_editTarget == EditorInteraction::Target::Tracks)
        exitTracksEditorState();
    else if (m_editTarget == EditorInteraction::Target::Parameters)
        exitParametersEditorState();

    m_editTarget = target;
    if (target == EditorInteraction::Target::PianoRoll)
        enterClipEditorState();
    else if (target == EditorInteraction::Target::Tracks)
        enterTracksEditorState();
    else if (target == EditorInteraction::Target::Parameters)
        enterParametersEditorState();
}

void MainMenuViewPrivate::onEditCommandCapabilitiesChanged() {
    if (m_editTarget == EditorInteraction::Target::PianoRoll)
        updateClipEditorActionState();
}

void MainMenuViewPrivate::onSelectAll() {
    editorViewController->requestEditCommand(EditorInteraction::Command::SelectAll);
}

void MainMenuViewPrivate::onDelete() {
    editorViewController->requestEditCommand(EditorInteraction::Command::DeleteSelection);
}

void MainMenuViewPrivate::onCut() {
    editorViewController->requestEditCommand(EditorInteraction::Command::Cut);
}

void MainMenuViewPrivate::onCopy() {
    editorViewController->requestEditCommand(EditorInteraction::Command::Copy);
}

void MainMenuViewPrivate::onPaste() {
    editorViewController->requestEditCommand(EditorInteraction::Command::Paste);
}

void MainMenuViewPrivate::onExtractPitchParam() {
    const auto singingClip =
        dynamic_cast<SingingClip *>(appModel->findClipById(appStatus->activeClipId));

    if (!singingClip or singingClip->clipType() != IClip::Singing) {
        // TODO: disable when non-singing clip is selected
        Toast::show(tr("Please select a singing clip first"));
        return;
    }

    QList<AudioClip *> clips;
    for (const auto track : appModel->tracks())
        for (auto clip : track->clips())
            if (clip->clipType() == IClip::Audio) {
                auto audioClip = dynamic_cast<AudioClip *>(clip);
                Q_ASSERT(audioClip);
                clips.append(audioClip);
            }
    if (clips.isEmpty()) {
        Toast::show(tr("Please add an audio file first"));
        return;
    }

    ExtractPitchParamDialog dialog(clips, q_ptr->commandWindow());
    dialog.setModality(Qt::WindowModal);
    if (dialog.exec() != QuickFormDialog::Accepted || dialog.selectedClipId == -1) {
        qDebug() << "User canceled get pitch param from audio clip";
        return;
    }
    const auto audioClip = dynamic_cast<AudioClip *>(appModel->findClipById(dialog.selectedClipId));
    Q_ASSERT(audioClip);
    pitchExtractController->runExtractPitch(audioClip, singingClip);
}

void MainMenuViewPrivate::onOctaveUp() {
    qDebug() << "MainMenuViewPrivate::onOctaveUp";
    const auto singingClip =
        dynamic_cast<SingingClip *>(appModel->findClipById(appStatus->activeClipId));
    Q_ASSERT(singingClip);

    clipController->onMoveNotes(appStatus->selectedNotes, 0, 12);
}

void MainMenuViewPrivate::onOctaveDown() {
    qDebug() << "MainMenuViewPrivate::onOctaveDown";
    const auto singingClip =
        dynamic_cast<SingingClip *>(appModel->findClipById(appStatus->activeClipId));
    Q_ASSERT(singingClip);

    clipController->onMoveNotes(appStatus->selectedNotes, 0, -12);
}

void MainMenuViewPrivate::onQuantize() {
    QuantizeDialog dialog(q_ptr->commandWindow());
    dialog.setProjectModal();
    dialog.setQuantize(appStatus->pianoRollQuantize);
    if (dialog.exec() != QuickFormDialog::Accepted)
        return;

    clipController->onQuantizeNotes(dialog.quantize(), dialog.quantizeStart(),
                                    dialog.quantizeLength());
}

void MainMenuViewPrivate::exitApp() {
    qDebug() << "MainMenuViewPrivate::exitApp";
    appController->quit();
}

void MainMenuViewPrivate::enterClipEditorState() {
    Q_Q(MainMenuView);
    updateClipEditorActionState();
    m_clipCanSelectAllConnection =
        connect(clipController, &ClipController::canSelectAllChanged, q,
                [this] { updateClipEditorActionState(); });
    m_noteSelectionConnection =
        connect(clipController, &ClipController::hasSelectedNotesChanged, q,
                [this] { updateClipEditorActionState(); });
}

void MainMenuViewPrivate::exitClipEditorState() {
    disconnect(m_clipCanSelectAllConnection);
    m_clipCanSelectAllConnection = {};
    actionSelectAll->setEnabled(false);

    disconnect(m_noteSelectionConnection);
    m_noteSelectionConnection = {};
    actionDelete->setEnabled(false);

    actionCut->setEnabled(false);

    actionCopy->setEnabled(false);

    actionPaste->setEnabled(false);

    actionOctaveUp->setEnabled(false);

    actionOctaveDown->setEnabled(false);

    actionFillLyrics->setEnabled(false);

    actionQuantize->setEnabled(false);
}

void MainMenuViewPrivate::updateClipEditorActionState() {
    const auto supports = [](const EditorInteraction::Command command) {
        return editorViewController->supportsEditCommand(command);
    };
    const auto hasSelectedNotes = clipController->hasSelectedNotes();
    const auto noteCommandsEnabled = supports(EditorInteraction::Command::SelectAll);

    actionSelectAll->setEnabled(noteCommandsEnabled && clipController->canSelectAll());
    actionDelete->setEnabled(supports(EditorInteraction::Command::DeleteSelection) &&
                             (!noteCommandsEnabled || hasSelectedNotes));
    actionCut->setEnabled(supports(EditorInteraction::Command::Cut) && hasSelectedNotes);
    actionCopy->setEnabled(supports(EditorInteraction::Command::Copy) && hasSelectedNotes);
    actionOctaveUp->setEnabled(noteCommandsEnabled && hasSelectedNotes);
    actionOctaveDown->setEnabled(noteCommandsEnabled && hasSelectedNotes);
    actionFillLyrics->setEnabled(noteCommandsEnabled && hasSelectedNotes);
    actionQuantize->setEnabled(noteCommandsEnabled);
    updatePasteActionState();
}

void MainMenuViewPrivate::enterTracksEditorState() {
    Q_Q(MainMenuView);

    const auto hasSelectedClips = !appStatus->selectedClips.get().isEmpty();
    actionCut->setEnabled(hasSelectedClips);
    actionCopy->setEnabled(hasSelectedClips);
    actionDelete->setEnabled(hasSelectedClips);
    updatePasteActionState();
    actionSelectAll->setEnabled(true);

    m_clipSelectionConnection =
        connect(appStatus, &AppStatus::clipSelectionChanged, q, [this](const QList<int> &clips) {
            const auto hasSelection = !clips.isEmpty();
            actionCut->setEnabled(hasSelection);
            actionCopy->setEnabled(hasSelection);
            actionDelete->setEnabled(hasSelection);
        });

    actionOctaveUp->setEnabled(false);
    actionOctaveDown->setEnabled(false);
    actionFillLyrics->setEnabled(false);
}

void MainMenuViewPrivate::exitTracksEditorState() {
    disconnect(m_clipSelectionConnection);
    m_clipSelectionConnection = {};

    actionCut->setEnabled(false);
    actionCopy->setEnabled(false);
    actionDelete->setEnabled(false);
    actionPaste->setEnabled(false);
    actionSelectAll->setEnabled(false);
}

void MainMenuViewPrivate::enterParametersEditorState() {
    using EditorInteraction::Command;
    using EditorInteraction::Target;
    actionCut->setEnabled(EditorInteraction::supportsCommand(Target::Parameters, Command::Cut));
    actionCopy->setEnabled(EditorInteraction::supportsCommand(Target::Parameters, Command::Copy));
    actionPaste->setEnabled(EditorInteraction::supportsCommand(Target::Parameters, Command::Paste));
    actionSelectAll->setEnabled(
        EditorInteraction::supportsCommand(Target::Parameters, Command::SelectAll));
    actionDelete->setEnabled(
        EditorInteraction::supportsCommand(Target::Parameters, Command::DeleteSelection));
}

void MainMenuViewPrivate::exitParametersEditorState() {
    actionCut->setEnabled(false);
    actionCopy->setEnabled(false);
    actionPaste->setEnabled(false);
    actionSelectAll->setEnabled(false);
    actionDelete->setEnabled(false);
}

void MainMenuViewPrivate::updatePasteActionState() {
    if (!editorViewController->supportsEditCommand(EditorInteraction::Command::Paste)) {
        actionPaste->setEnabled(false);
        return;
    }
    const auto mimeData = QGuiApplication::clipboard()->mimeData();
    if (!mimeData) {
        actionPaste->setEnabled(false);
        return;
    }
    if (m_editTarget == EditorInteraction::Target::PianoRoll)
        actionPaste->setEnabled(mimeData->hasFormat(
            ControllerGlobal::ElemMimeType.at(ControllerGlobal::NoteWithParams)));
    else if (m_editTarget == EditorInteraction::Target::Tracks)
        actionPaste->setEnabled(
            mimeData->hasFormat(ControllerGlobal::ElemMimeType.at(ControllerGlobal::Clip)));
    else
        actionPaste->setEnabled(false);
}

void MainMenuViewPrivate::initActions() {
    initFileActions();
    initEditActions();
}

void MainMenuViewPrivate::setActionShortcut(QAction *action, const QKeySequence &key,
                                            const Qt::ShortcutContext context) {
    action->setShortcut(key);
    action->setShortcutContext(context);
}

void MainMenuViewPrivate::applyEditCommandPresentation(QAction *action,
                                                       const EditorInteraction::Command command) {
    action->setText(EditorInteraction::commandText(command));
    action->setShortcuts(EditorInteraction::commandShortcuts(command));
    action->setShortcutContext(Qt::WidgetShortcut);
    const auto iconResource = EditorInteraction::commandIconResource(command);
    if (!iconResource.isEmpty())
        setMenuIcon(action, iconResource);
}

void MainMenuViewPrivate::initApplicationFileActions() {
    actionNew = new QAction(tr("&New"), this);
    setMenuIcon(actionNew, QStringLiteral(":/svg/icons/document_add_16_regular.svg"));
    setActionShortcut(actionNew, QKeySequence("Ctrl+N"), Qt::WindowShortcut);
    connect(actionNew, &QAction::triggered, this, [this] { newOrOpen(); });

    actionNewWindow = new QAction(tr("New Window"), this);
    setMenuIcon(actionNewWindow, QStringLiteral(":/svg/icons/window_new_16_regular.svg"));
    setActionShortcut(actionNewWindow, QKeySequence("Ctrl+Shift+N"), Qt::WindowShortcut);
    if (auto *windows = DocumentWindowManager::instance()) {
        connect(actionNewWindow, &QAction::triggered, windows, [windows] {
            if (!windows->terminating())
                windows->createDocument();
        });
    } else {
        actionNewWindow->setEnabled(false);
    }

    actionOpen = new QAction(tr("&Open..."), this);
    setMenuIcon(actionOpen, QStringLiteral(":/svg/icons/folder_open_16_regular.svg"));
    setActionShortcut(actionOpen, QKeySequence("Ctrl+O"), Qt::WindowShortcut);
    connect(actionOpen, &QAction::triggered, this, [this] { onOpen(); });

    actionClearRecentProjects = new QAction(tr("Clear Recent Projects"), this);
    setMenuIcon(actionClearRecentProjects, QStringLiteral(":/svg/icons/delete_16_regular.svg"));
    connect(actionClearRecentProjects, &QAction::triggered, this,
            [this] { onClearRecentProjects(); });

    actionExit = new QAction(tr("E&xit"), this);
    setMenuIcon(actionExit, QStringLiteral(":/svg/icons/arrow_exit_16_regular.svg"));
    setActionShortcut(actionExit, QKeySequence("Ctrl+Q"), Qt::WindowShortcut);
    if (auto *windows = DocumentWindowManager::instance();
        windows && windows->keepsRunningWithoutWindows()) {
        actionExit->setMenuRole(QAction::QuitRole);
    }
    connect(actionExit, &QAction::triggered, this, [this] { exitApp(); });
}

void MainMenuViewPrivate::initFileActions() {
    Q_Q(MainMenuView);
    initApplicationFileActions();
    actionClose = new QAction(tr("Close"), this);
    setMenuIcon(actionClose, QStringLiteral(":/svg/icons/dismiss_16_regular.svg"));
    setActionShortcut(actionClose, QKeySequence("Ctrl+W"), Qt::WindowShortcut);
    connect(actionClose, &QAction::triggered, this,
            [this, q, context = AppContext::instance<AppContext>()] {
                m_mainWindow->prepareDocumentWorkflow(q->commandWindow());
                if (auto *manager = DocumentWindowManager::instance()) {
                    if (manager->keepsRunningWithoutWindows()) {
                        if (auto *owner = q->commandWindow())
                            owner->close();
                    } else if (auto *document = manager->find(context)) {
                        manager->close(*document, TerminationSavePolicy::Prompt);
                    }
                } else {
                    documentWorkflowController->requestNew();
                }
            });

    // Every MainMenuView owns its action wiring. A detached panel window hosts
    // a second menu bar, so wiring these from MainWindow would leave its Save
    // commands silently inert. The rest of the file actions follow the same
    // pattern above and below.
    actionSave = new QAction(tr("&Save"), this);
    setMenuIcon(actionSave, QStringLiteral(":/svg/icons/save_16_regular.svg"));
    setActionShortcut(actionSave, QKeySequence("Ctrl+S"), Qt::WindowShortcut);
    connect(actionSave, &QAction::triggered, this, [this, q] {
        m_mainWindow->prepareDocumentWorkflow(q->commandWindow());
        documentWorkflowController->requestSave();
    });

    actionSaveAs = new QAction(tr("Save &as..."), this);
    setMenuIcon(actionSaveAs, QStringLiteral(":/svg/icons/save_edit_20_regular.svg"),
                QSize(20, 20));
    setActionShortcut(actionSaveAs, QKeySequence("Ctrl+Shift+S"), Qt::WindowShortcut);
    connect(actionSaveAs, &QAction::triggered, this, [this, q] {
        m_mainWindow->prepareDocumentWorkflow(q->commandWindow());
        documentWorkflowController->requestSaveAs();
    });

    actionImportMidi = new QAction(tr("MIDI file..."), this);
    setMenuIcon(actionImportMidi, QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    connect(actionImportMidi, &QAction::triggered, this, [this] { onImportMidiFile(); });

    actionImportDspx = new QAction(tr("DiffScope project file..."), this);
    setMenuIcon(actionImportDspx, QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    connect(actionImportDspx, &QAction::triggered, this, [this] { onImportDspxFile(); });

    actionImportLibreSVIP = new QAction(tr("Project file (LibreSVIP)..."), this);
    setMenuIcon(actionImportLibreSVIP, QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    connect(actionImportLibreSVIP, &QAction::triggered, this, [this] { onImportLibreSVIPFile(); });

    actionExportAudio = new QAction(tr("Audio file..."), this);
    setMenuIcon(actionExportAudio, QStringLiteral(":/svg/icons/arrow_export_16_regular.svg"));
    connect(actionExportAudio, &QAction::triggered, this, [this] { onExportAudioFile(); });
    actionExportAudioAdvanced = new QAction(tr("Audio file (advanced export)..."), this);
    connect(actionExportAudioAdvanced, &QAction::triggered, this,
            [this] { onExportAudioAdvancedFile(); });

    actionExportMidi = new QAction(tr("MIDI file..."), this);
    setMenuIcon(actionExportMidi, QStringLiteral(":/svg/icons/arrow_export_16_regular.svg"));
    connect(actionExportMidi, &QAction::triggered, this, [this] { onExportMidiFile(); });

    actionOpenPackageManager = new QAction(tr("Manage packages"), this);
    connect(actionOpenPackageManager, &QAction::triggered, this, [q] {
        auto *dialog = new PackageManagerDialog(q->commandWindow());
        connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
        dialog->show();
        dialog->requestActivate();
    });
}

void MainMenuViewPrivate::initEditActions() {
    Q_Q(MainMenuView);
    actionUndo = new QAction(tr("&Undo"), this);
    setMenuIcon(actionUndo, QStringLiteral(":/svg/icons/arrow_undo_16_regular.svg"));
    actionUndo->setEnabled(false);
    setActionShortcut(actionUndo, QKeySequence("Ctrl+Z"), Qt::WindowShortcut);
    actionUndo->setAutoRepeat(false);
    connect(actionUndo, &QAction::triggered, undoRedoController, &UndoRedoController::requestUndo);

    actionRedo = new QAction(tr("&Redo"), this);
    setMenuIcon(actionRedo, QStringLiteral(":/svg/icons/arrow_redo_16_regular.svg"));
    actionRedo->setEnabled(false);
    setActionShortcut(actionRedo, QKeySequence("Ctrl+Y"), Qt::WindowShortcut);
    actionRedo->setAutoRepeat(false);
    connect(actionRedo, &QAction::triggered, undoRedoController, &UndoRedoController::requestRedo);
    connect(historyManager, &HistoryManager::undoRedoChanged, this,
            [this](bool canUndo, const QString &undoName, bool canRedo, const QString &redoName) {
                onUndoRedoChanged(canUndo, undoName, canRedo, redoName);
            });

    using EditorInteraction::Command;

    actionSelectAll = new QAction(this);
    applyEditCommandPresentation(actionSelectAll, Command::SelectAll);
    actionSelectAll->setEnabled(false);
    connect(actionSelectAll, &QAction::triggered, this, [this] { onSelectAll(); });

    actionDelete = new QAction(this);
    applyEditCommandPresentation(actionDelete, Command::DeleteSelection);
    actionDelete->setEnabled(false);
    connect(actionDelete, &QAction::triggered, this, [this] { onDelete(); });

    actionCut = new QAction(this);
    applyEditCommandPresentation(actionCut, Command::Cut);
    connect(actionCut, &QAction::triggered, this, [this] { onCut(); });

    actionCopy = new QAction(this);
    applyEditCommandPresentation(actionCopy, Command::Copy);
    connect(actionCopy, &QAction::triggered, this, [this] { onCopy(); });

    actionPaste = new QAction(this);
    applyEditCommandPresentation(actionPaste, Command::Paste);
    connect(actionPaste, &QAction::triggered, this, [this] { onPaste(); });

    actionOctaveUp = new QAction(tr("Move an octave up"), this);
    setActionShortcut(actionOctaveUp, QKeySequence(Qt::CTRL | Qt::Key_Up), Qt::WindowShortcut);
    connect(actionOctaveUp, &QAction::triggered, this, [this] { onOctaveUp(); });

    actionOctaveDown = new QAction(tr("Move an octave down"), this);
    setActionShortcut(actionOctaveDown, QKeySequence(Qt::CTRL | Qt::Key_Down), Qt::WindowShortcut);
    connect(actionOctaveDown, &QAction::triggered, this, [this] { onOctaveDown(); });

    actionFillLyrics = new QAction(this);
    applyEditCommandPresentation(actionFillLyrics, Command::FillLyrics);
    actionFillLyrics->setEnabled(false);
    connect(actionFillLyrics, &QAction::triggered, this, [q] {
        editorViewController->requestEditCommand(Command::FillLyrics, q->commandWindow());
    });

    actionSearchLyrics = new QAction(this);
    applyEditCommandPresentation(actionSearchLyrics, Command::SearchLyrics);
    connect(actionSearchLyrics, &QAction::triggered, this, [q] {
        editorViewController->requestEditCommand(Command::SearchLyrics, q->commandWindow());
    });

    actionExtractPitchParam = new QAction(tr("Extract pitch parameter..."), this);
    connect(actionExtractPitchParam, &QAction::triggered, this, [this] { onExtractPitchParam(); });

    actionQuantize = new QAction(tr("Quantize..."), this);
    setActionShortcut(actionQuantize, QKeySequence("Q"), Qt::WidgetShortcut);
    actionQuantize->setEnabled(false);
    connect(actionQuantize, &QAction::triggered, this, [this] { onQuantize(); });
}

QList<QShortcut *> MainMenuViewPrivate::initEditShortcuts(QWindow *surface) {
    QList<QShortcut *> shortcuts;
    auto *editor = editorViewController;
    const auto context = ObjectContext::of(this);
    for (const auto command : EditorInteraction::commands()) {
        const auto keys = EditorInteraction::commandShortcuts(command);
        if (keys.isEmpty())
            continue;
        QList<QPointer<QShortcut>> commandShortcuts;
        for (const auto &key : keys) {
            auto *shortcut = EditorShortcutUtils::addWindow(
                surface, key, editor, [editor, command, context, surface] {
                    const SingletonRegistry::Scope scope(context);
                    editor->requestEditCommand(command, surface);
                });
            commandShortcuts.append(shortcut);
            shortcuts.append(shortcut);
        }
        const auto updateEnabled = [commandShortcuts, editor, command] {
            const bool enabled = editor->supportsEditCommand(command);
            for (const auto &shortcut : std::as_const(commandShortcuts)) {
                if (shortcut)
                    shortcut->setEnabled(enabled);
            }
        };
        for (const auto &shortcut : std::as_const(commandShortcuts)) {
            if (!shortcut)
                continue;
            QObject::connect(editor, &EditorViewController::activeEditTargetChanged,
                             shortcut.data(),
                             [updateEnabled](EditorInteraction::Target) { updateEnabled(); });
            QObject::connect(editor, &EditorViewController::editCommandCapabilitiesChanged,
                             shortcut.data(), updateEnabled);
        }
        updateEnabled();
    }
    return shortcuts;
}

QuickMenu *MainMenuViewPrivate::buildApplicationFileMenu() {
    Q_Q(MainMenuView);
    menuFile = new QuickMenu(tr("&File"), q);
    menuFile->addAction(actionNew);
    menuFile->addAction(actionNewWindow);
    menuFile->addAction(actionOpen);

    menuRecentProjects = new QuickMenu(tr("Recent Projects"), q);
    connect(menuRecentProjects, &QuickMenu::aboutToShow, this, [this] { refreshRecentProjectsMenu(); });
    connect(documentWorkflowController, &DocumentWorkflowController::recentProjectFilesChanged,
            this, [this] { refreshRecentProjectsMenu(); });
    refreshRecentProjectsMenu();
    menuFile->addMenu(menuRecentProjects);
    return menuFile;
}

QuickMenu *MainMenuViewPrivate::buildFileMenu() {
    Q_Q(MainMenuView);
    buildApplicationFileMenu();
    menuFile->addAction(actionClose);

    menuFile->addSeparator();
    menuFile->addAction(actionSave);
    menuFile->addAction(actionSaveAs);

    menuFile->addSeparator();

    menuImport = new QuickMenu(tr("Import"), q);
    setMenuIcon(menuImport->menuAction(),
                QStringLiteral(":/svg/icons/arrow_import_16_regular.svg"));
    menuImport->addAction(actionImportMidi);
    menuImport->addAction(actionImportDspx);
    menuImport->addAction(actionImportLibreSVIP);
    menuFile->addMenu(menuImport);

    menuExport = new QuickMenu(tr("Export"), q);
    setMenuIcon(menuExport->menuAction(),
                QStringLiteral(":/svg/icons/arrow_export_16_regular.svg"));
    menuExport->addAction(actionExportAudio);
    menuExport->addAction(actionExportAudioAdvanced);
    menuExport->addAction(actionExportMidi);
    menuFile->addMenu(menuExport);

    menuFile->addSeparator();

    menuFile->addAction(actionOpenPackageManager);
    menuFile->addSeparator();

    menuFile->addAction(actionExit);
    return menuFile;
}

QuickMenu *MainMenuViewPrivate::buildEditMenu() {
    Q_Q(MainMenuView);
    menuEdit = new QuickMenu(tr("&Edit"), q);
    menuEdit->addAction(actionUndo);
    menuEdit->addAction(actionRedo);

    menuEdit->addSeparator();

    menuEdit->addAction(actionSelectAll);
    menuEdit->addAction(actionDelete);

    menuEdit->addSeparator();

    menuEdit->addAction(actionCut);
    menuEdit->addAction(actionCopy);
    menuEdit->addAction(actionPaste);

    menuEdit->addSeparator();

    menuEdit->addAction(actionOctaveUp);
    menuEdit->addAction(actionOctaveDown);

    menuEdit->addSeparator();

    menuEdit->addAction(actionQuantize);

    menuEdit->addSeparator();

    menuEdit->addAction(actionFillLyrics);
    menuEdit->addAction(actionSearchLyrics);

    menuEdit->addSeparator();

    menuEdit->addAction(actionExtractPitchParam);
    return menuEdit;
}

QuickMenu *MainMenuViewPrivate::buildOptionsMenu() {
    Q_Q(MainMenuView);
    const auto openOptions = [this, q](const AppOptionsGlobal::Option option) {
        m_mainWindow->openAppOptions(option, q->commandWindow());
    };

    actionGeneralOptions = new QAction(tr("&General..."), this);
    setMenuIcon(actionGeneralOptions, QStringLiteral(":/svg/icons/settings_16_regular.svg"));
    connect(actionGeneralOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::General); });
    actionEditorOptions = new QAction(tr("&Edit..."), this);
    setMenuIcon(actionEditorOptions, QStringLiteral(":/svg/icons/edit_16_regular.svg"));
    connect(actionEditorOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Editor); });
    actionAudioSettings = new QAction(tr("&Audio..."), this);
    setMenuIcon(actionAudioSettings, QStringLiteral(":/svg/icons/speaker_2_16_regular.svg"));
    connect(actionAudioSettings, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Audio); });
    actionMidiSettings = new QAction(tr("&MIDI..."), this);
    setMenuIcon(actionMidiSettings, QStringLiteral(":/svg/icons/midi_16_regular.svg"));
    connect(actionMidiSettings, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Midi); });
    // const auto actionLanguageOptions = new QAction(tr("&Language..."), this);
    // connect(actionLanguageOptions, &QAction::triggered, this, [] {
    //     AppOptionsDialog dialog(AppOptionsGlobal::Option::Language);
    //     dialog.exec();
    // });
    actionInferenceOptions = new QAction(tr("&Inference..."), this);
    setMenuIcon(actionInferenceOptions, QStringLiteral(":/svg/icons/sparkle_16_regular.svg"));
    connect(actionInferenceOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Inference); });
    actionFileDataOptions = new QAction(tr("Files and &Data..."), this);
    setMenuIcon(actionFileDataOptions, QStringLiteral(":/svg/icons/folder_16_regular.svg"));
    connect(actionFileDataOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::FileData); });
    actionAutomationOptions = new QAction(tr("A&utomation..."), this);
    setMenuIcon(actionAutomationOptions, QStringLiteral(":/svg/icons/flow_16_regular.svg"));
    connect(actionAutomationOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::Automation); });
    actionDeveloperOptions = new QAction(tr("&Developer Options..."), this);
    setMenuIcon(actionDeveloperOptions, QStringLiteral(":/svg/icons/code_16_regular.svg"));
    connect(actionDeveloperOptions, &QAction::triggered, this,
            [openOptions] { openOptions(AppOptionsGlobal::Option::DeveloperOptions); });

    menuOptions = new QuickMenu(tr("&Options"), q);
    menuOptions->addAction(actionGeneralOptions);
    menuOptions->addAction(actionEditorOptions);
    menuOptions->addAction(actionAudioSettings);
    menuOptions->addAction(actionMidiSettings);
    // menuOptions->addAction(actionLanguageOptions);
    menuOptions->addAction(actionInferenceOptions);
    menuOptions->addAction(actionFileDataOptions);
    menuOptions->addAction(actionAutomationOptions);
    menuOptions->addSeparator();
    menuOptions->addAction(actionDeveloperOptions);
    return menuOptions;
}

QuickMenu *MainMenuViewPrivate::buildHelpMenu() {
    Q_Q(MainMenuView);
    actionCheckForUpdates = new QAction(tr("Check for updates"), this);
    setMenuIcon(actionCheckForUpdates, QStringLiteral(":/svg/icons/info_16_regular.svg"));
    connect(actionCheckForUpdates, &QAction::triggered, this,
            [=] { Toast::show(tr("You are already up to date")); });
    actionAbout = new QAction(tr("About..."), this);
    setMenuIcon(actionAbout, QStringLiteral(":/svg/icons/info_16_regular.svg"));
    connect(actionAbout, &QAction::triggered, this, [this] {
        auto *dialog = new AboutDialog(q_ptr->commandWindow());
        connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
        dialog->show();
        dialog->requestActivate();
    });

    actionOpenLogFolder = new QAction(tr("Open Log Folder..."), this);
    setMenuIcon(actionOpenLogFolder, QStringLiteral(":/svg/icons/folder_open_16_regular.svg"));
    connect(actionOpenLogFolder, &QAction::triggered, this,
            [] { AppLogDirectory::openLogDirectory(); });

    actionOpenDumpFolder = new QAction(tr("Open Dump Folder..."), this);
    setMenuIcon(actionOpenDumpFolder, QStringLiteral(":/svg/icons/folder_open_16_regular.svg"));
    connect(actionOpenDumpFolder, &QAction::triggered, this,
            [] { AppDumpDirectory::openDumpDirectory(); });

    menuHelp = new QuickMenu(tr("&Help"), q);
    menuHelp->addAction(actionCheckForUpdates);
    menuHelp->addAction(actionAbout);
    menuHelp->addAction(actionOpenLogFolder);
    menuHelp->addAction(actionOpenDumpFolder);
    return menuHelp;
}

void MainMenuViewPrivate::retranslateUi() {
    actionNew->setText(tr("&New"));
    actionNewWindow->setText(tr("New Window"));
    actionOpen->setText(tr("&Open..."));
    actionClearRecentProjects->setText(tr("Clear Recent Projects"));
    actionExit->setText(tr("E&xit"));
    menuFile->setTitle(tr("&File"));
    menuRecentProjects->setTitle(tr("Recent Projects"));
    refreshRecentProjectsMenu(true);
    if (!m_mainWindow)
        return;
    menuWindow->setTitle(MainMenuView::tr("&Window"));
    actionClose->setText(tr("Close"));
    m_undoName = historyManager->undoActionName();
    m_redoName = historyManager->redoActionName();
    actionSave->setText(tr("&Save"));
    actionSaveAs->setText(tr("Save &as..."));
    actionImportMidi->setText(tr("MIDI file..."));
    actionImportDspx->setText(tr("DiffScope project file..."));
    actionImportLibreSVIP->setText(tr("Project file (LibreSVIP)..."));
    actionExportAudio->setText(tr("Audio file..."));
    actionExportAudioAdvanced->setText(tr("Audio file (advanced export)..."));
    actionExportMidi->setText(tr("MIDI file..."));
    actionOpenPackageManager->setText(tr("Manage packages"));

    actionUndo->setText(tr("&Undo") + " " + m_undoName);
    actionRedo->setText(tr("&Redo") + " " + m_redoName);
    using EditorInteraction::Command;
    actionSelectAll->setText(EditorInteraction::commandText(Command::SelectAll));
    actionDelete->setText(EditorInteraction::commandText(Command::DeleteSelection));
    actionCut->setText(EditorInteraction::commandText(Command::Cut));
    actionCopy->setText(EditorInteraction::commandText(Command::Copy));
    actionPaste->setText(EditorInteraction::commandText(Command::Paste));
    actionOctaveUp->setText(tr("Move an octave up"));
    actionOctaveDown->setText(tr("Move an octave down"));
    actionQuantize->setText(tr("Quantize..."));
    actionFillLyrics->setText(EditorInteraction::commandText(Command::FillLyrics));
    actionSearchLyrics->setText(EditorInteraction::commandText(Command::SearchLyrics));
    actionExtractPitchParam->setText(tr("Extract pitch parameter..."));

    actionGeneralOptions->setText(tr("&General..."));
    actionEditorOptions->setText(tr("&Edit..."));
    actionAudioSettings->setText(tr("&Audio..."));
    actionMidiSettings->setText(tr("&MIDI..."));
    actionInferenceOptions->setText(tr("&Inference..."));
    actionFileDataOptions->setText(tr("Files and &Data..."));
    actionAutomationOptions->setText(tr("A&utomation..."));
    actionDeveloperOptions->setText(tr("&Developer Options..."));
    actionCheckForUpdates->setText(tr("Check for updates"));
    actionAbout->setText(tr("About..."));
    actionOpenLogFolder->setText(tr("Open Log Folder..."));
    actionOpenDumpFolder->setText(tr("Open Dump Folder..."));

    menuImport->setTitle(tr("Import"));
    menuExport->setTitle(tr("Export"));
    menuEdit->setTitle(tr("&Edit"));
    menuOptions->setTitle(tr("&Options"));
    menuHelp->setTitle(tr("&Help"));
    retranslateOverflowUi();
}

void MainMenuViewPrivate::setMenuIcon(QAction *action, const QString &path, const QSize &size) {
    action->setIcon(IconUtils::createTintedSvgIcon(path, size, m_iconColor, m_iconDisabledColor));
    m_tintedActions.insert(action, {path, size});
}

void MainMenuViewPrivate::rebuildIcons() {
    for (auto it = m_tintedActions.constBegin(); it != m_tintedActions.constEnd(); ++it)
        it.key()->setIcon(IconUtils::createTintedSvgIcon(it.value().first, it.value().second,
                                                         m_iconColor, m_iconDisabledColor));
}
