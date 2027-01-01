#ifndef DS_EDITOR_LITE_LYRICDIALOG_H
#define DS_EDITOR_LITE_LYRICDIALOG_H

#include <lite/ProjectModel/AppModel/SingingClip.h>

#include "Modules/FillLyric/LyricTab.h"
#include "Modules/FillLyric/LangCommon.h"
#include <lite/ProjectModel/AppModel/SingerIdentifier.h>

#include "UI/Dialogs/Base/QuickFormDialog.h"
#include <QStringListModel>

namespace FillLyric {
    class SplitterConfigTab;
    class TaggerConfigTab;
    class RuleTestTab;
}

class Note;

struct LyricResult {
    QList<LangNote> langNotes;
    bool skipSlur = false;
};

class LyricDialog final : public QuickFormDialog {
    Q_OBJECT
    Q_PROPERTY(int currentTab READ currentTab WRITE setCurrentTab NOTIFY currentTabChanged)
    Q_PROPERTY(QObject *splitterPage READ splitterPage NOTIFY pagesChanged)
    Q_PROPERTY(QObject *taggerPage READ taggerPage NOTIFY pagesChanged)
    Q_PROPERTY(QObject *testPage READ testPage NOTIFY pagesChanged)

public:
    explicit LyricDialog(SingingClip *clip, const QList<Note *> &notes, SingerIdentifier singer,
                         FillLyric::LyricLanguageContextPtr languageContext = {},
                         WindowDialogs::Owner parent = nullptr);
    ~LyricDialog() override;

    void setLangNotes() const;

    bool isReady() const {
        return sceneReady() && m_lyricTab->isReady();
    }

    LyricResult noteResult() const;
    LyricResult exportLangNotes() const;
    int currentTab() const { return m_currentTab; }
    void setCurrentTab(int index);
    QObject *splitterPage() const;
    QObject *taggerPage() const;
    QObject *testPage() const;

signals:
    void currentTabChanged();
    void pagesChanged();

protected:
    void accept() override;

private:
    void updateTranslations();
    void ensureTabInitialized(int index);
    int lyricCompactWidthFor(int expandedWidth) const;

    void shrinkWindowRight(const int &newWidth);
    void expandWindowRight();

    static void _on_modifyOption(const FillLyric::LyricTabConfig &config);

    QStringListModel m_tabTitles;
    int m_currentTab = 0;
    FillLyric::LyricTab *m_lyricTab;

    FillLyric::SplitterConfigTab *m_splitterConfigTab = nullptr;
    FillLyric::TaggerConfigTab *m_taggerConfigTab = nullptr;
    FillLyric::RuleTestTab *m_ruleTestTab = nullptr;

    LyricResult m_noteResult;
    bool m_lyricPreviewVisible = true;
    int m_lyricCompactWidth = 0;
};

#endif // DS_EDITOR_LITE_LYRICDIALOG_H
