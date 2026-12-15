#include "SearchDialog.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/EditorViewController.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/Support/ObjectContext.h>
#include <QGuiApplication>
#include <QScreen>

SearchDialog::SearchDialog(SingingClip *clip, WindowDialogs::Owner parent)
    : QuickFormDialog(parent), m_clip(clip) {
    setProjectModal();
    if (clip)
        connect(clip, &QObject::destroyed, this, &SearchDialog::reject);
    setTitle(tr("Search Lyrics"));
    setFormMargins({21, 21, 21, 9});
    setFormSource(QUrl(QStringLiteral("qrc:/ui/SearchLyrics.qml")),
                  {{"controller", QVariant::fromValue(this)}});
    setMinimumWidth(320);
    resize(320, 300);
}

void SearchDialog::placeInitialWindow() {
    if (!transientParent() || !screen() || QGuiApplication::platformName() == QStringLiteral("cocoa")) {
        QuickDialogWindow::placeInitialWindow();
        return;
    }
    const auto bounds = screen()->geometry();
    setFramePosition({bounds.left() + bounds.width() * 3 / 4 - width() / 2,
                      bounds.top() + bounds.height() / 4 - height() / 2});
}

QString SearchDialog::resultCountText() const {
    return tr("Found %L1 matches").arg(m_noteIds.size());
}

void SearchDialog::search(const QString &text, const QString &mode, bool caseSensitive, bool regex) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    m_matches.clear();
    m_noteIds.clear();
    m_currentRow = -1;
    if (auto *runtime = AppContext::instance<Automation::CoreRuntime>(); runtime && m_clip) {
        const auto matches = runtime->notes().searchNotes(
            runtime->documentVersion().documentId, Automation::ClipId(m_clip->id()),
            text, mode, caseSensitive, regex);
        if (matches) {
            for (const auto &match : matches.get()) {
                m_matches.append(QStringLiteral("%1 (%2)").arg(
                    match.lyric, appModel->getBarBeatTickTime(m_clip->start() + match.localStart)));
                m_noteIds.append(match.noteId.value());
            }
        }
    }
    emit resultsChanged();
    if (m_noteIds.isEmpty())
        emit currentRowChanged();
    else
        selectRow(0);
}

void SearchDialog::selectRow(int row) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    if (!m_clip || row < 0 || row >= m_noteIds.size())
        return;
    auto *note = m_clip->findNoteById(m_noteIds[row]);
    if (!note)
        return;
    m_currentRow = row;
    emit currentRowChanged();
    editorViewController->showBottomPanelPage(QStringLiteral("ClipEditor"));
    editorViewController->centerPianoRollAt(note->globalStart(), note->keyIndex());
    clipController->selectNotes({note->id()}, true);
}

void SearchDialog::step(int direction) {
    const int count = m_noteIds.size();
    if (count)
        selectRow((m_currentRow + (direction < 0 ? -1 : 1) + count) % count);
}
