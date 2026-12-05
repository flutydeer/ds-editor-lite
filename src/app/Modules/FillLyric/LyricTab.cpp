#include "Modules/FillLyric/LyricTab.h"
#include "UI/Dialogs/Base/MessageDialog.h"

#include "Modules/FillLyric/Controls/CellList.h"
#include "Modules/FillLyric/Controls/LyricCell.h"

#include <algorithm>

#include <QApplication>
#include <QStyle>

#include "Modules/FillLyric/Utils/G2pService.h"

#include "Modules/FillLyric/Utils/SplitLyric.h"

namespace FillLyric {
    // R16: UI 层统一 QStringList，调用 G2pService/LyricSplitter 时转 std::vector<std::string>
    static std::vector<std::string> toStdVector(const QStringList &qsl) {
        std::vector<std::string> v;
        v.reserve(static_cast<size_t>(qsl.size()));
        for (const auto &s : qsl) {
            const auto bytes = s.toUtf8();
            v.emplace_back(bytes.constData(), static_cast<size_t>(bytes.size()));
        }
        return v;
    }

    LyricTab::LyricTab(const QList<LangNote> &langNotes, SingerIdentifier singer,
                       const srt::g2p::LanguageService &languageService,
                       LyricLanguageContextPtr languageContext, const LyricTabConfig &config,
                       QQuickItem *parent)
        : QQuickItem(parent), m_g2pService(std::move(singer), languageService),
          m_inputVisible(config.lyricBaseVisible), m_previewVisible(config.lyricExtVisible) {
        m_languageContext = std::move(languageContext);
        for (const auto &langNote : langNotes) {
            m_langNotes.append(new LangNote(langNote));
            m_declaredLanguages.append(langNote.language);
        }

        m_input = new LyricInputItem(config, m_languageContext, this);
        m_preview =
            new LyricPreviewItem(&m_notesCount, config, m_languageContext, &m_g2pService, this);
        connect(m_input, &QQuickItem::implicitWidthChanged, this, &LyricTab::layoutPanes);
        connect(qGuiApp, &QGuiApplication::layoutDirectionChanged, this, &LyricTab::layoutPanes);

        connect(m_input, &LyricInputItem::modifyOption, this, &LyricTab::modifyOption);
        connect(m_preview, &LyricPreviewItem::modifyOption, this, &LyricTab::modifyOption);

        connect(m_input, &LyricInputItem::reReadNoteRequested, this,
                [this] { setLangNotes(false); });
        connect(m_input, &LyricInputItem::toTableRequested, this,
                &LyricTab::onBtnToTableClicked);
        connect(m_preview, &LyricPreviewItem::insertTextRequested, this,
                &LyricTab::onBtnInsertTextClicked);

        connect(m_input, &LyricInputItem::lyricPrevRequested, this, [this] {
            m_previewVisible = !m_previewVisible;
            m_preview->setVisible(m_previewVisible);
            layoutPanes();
            if (m_previewVisible && !m_previewInitialized)
                initializeOriginalNotesPreview();
            m_input->setToTableVisible(m_previewVisible);
            m_input->setLyricPrevText(m_previewVisible ? tr("Fold Preview")
                                                                              : tr("Lyric Prev"));
            if (m_previewVisible) {
                Q_EMIT this->expandWindowRight();
            } else {
                Q_EMIT this->shrinkWindowRight();
            }
            modifyOption();
        });

        connect(m_preview, &LyricPreviewItem::foldLeftRequested, this, [this] {
            m_inputVisible = !m_inputVisible;
            m_input->setVisible(m_inputVisible);
            layoutPanes();
            m_preview->setFoldLeftText(m_inputVisible ? tr("Fold Left")
                                                                             : tr("Expand Left"));
            modifyOption();
        });

        const bool baseVisible = config.lyricBaseVisible;
        const bool extVisible = config.lyricExtVisible;

        if (!baseVisible) {
            m_input->setVisible(baseVisible);
            m_preview->setFoldLeftText(tr("Expand Left"));
        }

        if (!extVisible) {
            m_preview->setVisible(extVisible);
            m_input->setToTableVisible(false);
            m_input->setLyricPrevText(tr("Lyric Prev"));
        } else {
            m_input->setLyricPrevText(tr("Fold Preview"));
        }

        m_input->setSkipSlur(config.baseSkipSlur);
        connect(m_input, &LyricInputItem::splitOptionChanged, this,
                [this] { setLangNotes(false); });
        connect(m_input, &LyricInputItem::languageChoiceChanged, this,
                &LyricTab::onLanguageChoiceChanged);
    }

    LyricTab::~LyricTab() {
        qDeleteAll(m_langNotes);
        m_langNotes.clear();
    }

    int LyricTab::paneSpacing() {
        return qMax(0, QApplication::style()->pixelMetric(QStyle::PM_LayoutHorizontalSpacing));
    }

    void LyricTab::layoutPanes() {
        const int gap = m_inputVisible && m_previewVisible ? paneSpacing() : 0;
        const qreal available = qMax(0.0, width() - gap);
        const qreal inputWidth = !m_inputVisible ? 0 : !m_previewVisible ? available
            : qMin(available, qMax(m_input->implicitWidth(), qreal(qRound(available / 3))));
        const qreal previewWidth = available - inputWidth;
        const auto panelHeight = qMax(0.0, height() - 20);
        const bool rtl = QGuiApplication::layoutDirection() == Qt::RightToLeft;
        m_input->setPosition({rtl ? previewWidth + gap : 0, 10});
        m_preview->setPosition({rtl ? 0 : inputWidth + gap, 10});
        m_input->setSize({inputWidth, panelHeight});
        m_preview->setSize({previewWidth, panelHeight});
    }

    void LyricTab::geometryChange(const QRectF &geometry, const QRectF &previous) {
        QQuickItem::geometryChange(geometry, previous);
        if (geometry.size() != previous.size())
            layoutPanes();
    }

    const LyricLanguageContext &LyricTab::languageContext() const {
        return *m_languageContext;
    }

    void LyricTab::resetOriginalNotesG2p() {
        // Only the derived conversion output is rebuilt. The language a note
        // declares and the pronunciation it edited are user state, so a rebuilt
        // preview must not re-detect them.
        if (m_declaredLanguages.size() != m_langNotes.size())
            m_declaredLanguages.clear();
        for (qsizetype i = 0; i < m_langNotes.size(); ++i) {
            auto *note = m_langNotes.at(i);
            note->language = m_declaredLanguages.value(static_cast<int>(i), note->language);
            note->g2pId = kUnknownG2pId;
            note->syllable.clear();
            note->candidates.clear();
        }
        m_originalNotesG2pReady = false;
    }

    void LyricTab::ensureOriginalNotesG2p() {
        if (m_originalNotesG2pReady)
            return;

        QList<LangNote> inputNotes;
        inputNotes.reserve(m_langNotes.size());
        for (const auto &note : m_langNotes)
            inputNotes.append(*note);

        const auto g2pResults = m_g2pService.convert(inputNotes, languageContext());
        const int resultCount =
            std::min(static_cast<int>(m_langNotes.size()), static_cast<int>(g2pResults.size()));
        for (int i = 0; i < resultCount; i++) {
            if (m_langNotes[i]->language == QStringLiteral("unknown"))
                m_langNotes[i]->language = g2pResults[i].language;
            if (m_langNotes[i]->g2pId == kUnknownG2pId || m_langNotes[i]->g2pId.isEmpty())
                m_langNotes[i]->g2pId = g2pResults[i].g2pId;
            m_langNotes[i]->syllable = g2pResults[i].pronunciation;
            m_langNotes[i]->candidates = g2pResults[i].candidates;
        }
        m_originalNotesG2pReady = true;
    }

    void LyricTab::initializeOriginalNotesPreview() {
        ensureOriginalNotesG2p();

        QList<LangNote> langNotes;
        for (const auto &langNote : m_langNotes) {
            if (m_input->skipSlur() &&
                (langNote->g2pId == kSlurLyric || langNote->lyric == "-"))
                continue;
            langNotes.append(*langNote);
        }

        m_notesCount = static_cast<int>(langNotes.size());
        m_preview->init({langNotes});
        m_previewInitialized = true;
    }

    void LyricTab::onLanguageChoiceChanged() {
        const auto apply = [this](bool confirmed) {
            if (confirmed)
                setLangNotes(false);
            else
                m_input->revertLanguageChoice();
            emit languageChoiceChanged();
        };
        if (m_previewVisible && previewHasRevisions())
            confirm(tr("Changing the language rebuilds the preview and discards your revisions. Continue?"),
                    false, apply);
        else
            apply(true);
    }

    void LyricTab::confirm(const QString &question, bool defaultYes, std::function<void(bool)> answer) {
        auto *dialog = new MessageDialog(tr("Preview Lyric"), question, window());
        dialog->setModality(Qt::WindowModal);
        const auto add = [dialog](bool yes) {
            dialog->addButton(QCoreApplication::translate("QPlatformTheme", yes ? "&Yes" : "&No"),
                              int(yes), yes ? QDialogButtonBox::YesRole : QDialogButtonBox::NoRole);
        };
        add(defaultYes);
        add(!defaultYes);
        connect(dialog, &MessageDialog::buttonChosen, this,
                [answer = std::move(answer)](int id) { answer(id == 1); });
        connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
        dialog->show();
    }

    bool LyricTab::previewHasRevisions() const {
        for (const auto *cellList : m_preview->cellLists()) {
            for (const auto *cell : cellList->m_cells) {
                if (cell->note()->revised)
                    return true;
            }
        }
        return false;
    }

    void LyricTab::setLangNotes(const bool warn) {
        const bool skipSlurRes = m_input->skipSlur();

        if (warn) {
            confirm(tr("Split the lyric into Preview window?"), true, [this, skipSlurRes](bool yes) {
                if (yes)
                    setLangNotes(false);
                else {
                    m_input->setSkipSlur(!skipSlurRes);
                    modifyOption();
                }
            });
            return;
        }

        QStringList lyrics;
        const auto currentText = m_input->lyricText();
        if (currentText.trimmed().isEmpty()) {
            // The dialog opens before the text is populated, so the first
            // rebuild starts from the notes it was opened with.
            for (const auto &langNote : m_langNotes) {
                if (skipSlurRes && (langNote->g2pId == kSlurLyric || langNote->lyric == "-"))
                    continue;
                lyrics.append(langNote->lyric);
            }
        } else {
            // Re-split the text on screen, so lyrics typed since the last
            // split survive a language change instead of being replaced by
            // the notes they were derived from.
            qDeleteAll(m_langNotes);
            m_langNotes.clear();
            m_declaredLanguages.clear();
            const auto split = m_input->splitLyric(currentText);
            for (const auto &line : split) {
                for (const auto &langNote : line) {
                    m_langNotes.append(new LangNote(langNote));
                    m_declaredLanguages.append(langNote.language);
                    if (skipSlurRes &&
                        (langNote.g2pId == kSlurLyric || langNote.lyric == "-"))
                        continue;
                    lyrics.append(langNote.lyric);
                }
            }
        }
        m_notesCount = static_cast<int>(lyrics.size());
        m_input->setLyricText(lyrics.join(" "));
        m_previewInitialized = false;
        resetOriginalNotesG2p();
        if (m_previewVisible)
            initializeOriginalNotesPreview();
    }

    QList<QList<LangNote>> LyricTab::exportLangNotes() const {
        if (m_previewVisible) {
            return this->modelExport();
        }
        auto langNotes = m_input->splitLyric(m_input->lyricText());

        QList<QList<LangNote>> result;
        for (auto &notes : langNotes) {
            const auto g2pResults = m_g2pService.convert(notes, languageContext());
            for (int i = 0; i < g2pResults.size(); i++) {
                if (notes[i].language == QStringLiteral("unknown"))
                    notes[i].language = g2pResults[i].language;
                if (notes[i].g2pId == kUnknownG2pId || notes[i].g2pId.isEmpty())
                    notes[i].g2pId = g2pResults[i].g2pId;
                notes[i].syllable = g2pResults[i].pronunciation;
                notes[i].candidates = g2pResults[i].candidates;
            }
            result.append(notes);
        }
        return result;
    }

    QList<QList<LangNote>> LyricTab::modelExport() const {
        const auto cellLists = m_preview->cellLists();

        QList<QList<LangNote>> noteList;
        for (const auto &cellList : cellLists) {
            QList<LangNote> notes;
            for (const auto &cell : cellList->m_cells) {
                const auto note = cell->note();
                notes.append(*note);
            }
            noteList.append(notes);
        }
        return noteList;
    }

    bool LyricTab::exportSkipSlur() const {
        return m_input->skipSlur();
    }

    void LyricTab::onBtnInsertTextClicked() {
        const QString text = m_input->lyricText();
        if (text.isEmpty())
            return;
        m_preview->init(
            LyricSplitter::splitAuto(text, toStdVector(languageContext().priorityLanguages())));
        m_previewInitialized = true;
    }

    void LyricTab::onBtnToTableClicked() {
        const QString text = m_input->lyricText();
        const auto splitRes = m_input->splitLyric(text);

        confirm(tr("Split the lyric into Preview window?"), true, [this, splitRes](bool yes) {
            if (yes) {
                m_preview->init(splitRes);
                m_previewInitialized = true;
            }
        });
    }

    void LyricTab::modifyOption() {
        Q_EMIT this->modifyOptionSignal(
            {m_inputVisible, m_previewVisible,
             m_input->fontSize(), m_input->skipSlur(),
             m_input->splitMode(), m_preview->fontSize()});
    }
} // namespace FillLyric
