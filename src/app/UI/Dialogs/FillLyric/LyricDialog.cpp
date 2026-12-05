#include "LyricDialog.h"
#include "UI/Utils/EditorQmlEngine.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include <QApplication>

#include <lite/ProjectModel/AppModel/Note.h>
#include "Model/AppOptions/AppOptions.h"
#include "Modules/FillLyric/Widgets/SplitterConfigTab.h"
#include "Modules/FillLyric/Widgets/TaggerConfigTab.h"
#include "Modules/FillLyric/Widgets/RuleTestTab.h"
#include "Modules/FillLyric/Utils/TextSplitter.h"
#include "Modules/FillLyric/Utils/TextTagger.h"
#include <lite/SynthrtEngine/SynthrtEngine.h>
#include <QScreen>

namespace {
    constexpr int kLyricTabIndex = 0;
    constexpr int kSplitterTabIndex = 1;
    constexpr int kTaggerTabIndex = 2;
    constexpr int kRuleTestTabIndex = 3;
    constexpr int kLyricBaseStretch = 1;
    constexpr int kLyricPreviewStretch = 2;
    constexpr int kLyricCompactPadding = 20;
    constexpr int kMinimumLyricCompactWidth = 300;

    void resizeLyricWindow(QWindow &window, QSize requested, QSize formMinimum) {
        const QSize available = window.screen()->availableSize();
        const QSize minimum = formMinimum.boundedTo(available);
        window.setMinimumSize(minimum);
        if (!window.windowStates().testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen))
            window.resize(requested.expandedTo(minimum).boundedTo(available));
    }

    QList<LangNote> lyricNotes(const SingingClip &clip, const QList<Note *> &notes) {
        const auto singerInfo = clip.singerInfo();
        QList<LangNote> result;
        result.reserve(notes.size());
        for (const auto *note : notes) {
            LangNote entry(note->lyric());
            entry.syllable = note->pronunciation().original;
            entry.syllableRevised = note->pronunciation().edited;
            entry.candidates = note->pronCandidates();
            entry.language = note->language().isEmpty() ? QStringLiteral("unknown") : note->language();
            entry.g2pId = note->isSlur() ? kSlurLyric : singerInfo.g2pId(note->resolvedLanguage());
            result.append(std::move(entry));
        }
        return result;
    }
}

LyricDialog::LyricDialog(SingingClip *clip, const QList<Note *> &notes, SingerIdentifier singer,
                         FillLyric::LyricLanguageContextPtr languageContext, WindowDialogs::Owner parent)
    : QuickFormDialog(parent) {
    setProjectModal();
    setFlag(Qt::WindowMaximizeButtonHint);
    updateTranslations();
    setDefaultCommand(-1);

    const auto size = screen()->availableSize();
    resizeLyricWindow(*this, {int(size.width() * 0.6), int(size.height() * 0.6)}, {720, 450});

    const bool lyricExtVisible = appOptions->fillLyric()->extVisible;
    m_lyricPreviewVisible = lyricExtVisible;
    m_lyricTab = new FillLyric::LyricTab(
        lyricNotes(*clip, notes), std::move(singer), SynthrtEngine::instance().languageService(),
        std::move(languageContext),
        {appOptions->fillLyric()->baseVisible, lyricExtVisible,
         appOptions->fillLyric()->textEditFontSize, appOptions->fillLyric()->skipSlur,
         appOptions->fillLyric()->splitMode, appOptions->fillLyric()->viewFontSize});

    m_lyricCompactWidth = lyricCompactWidthFor(width());
    if (!lyricExtVisible) {
        shrinkWindowRight(m_lyricCompactWidth);
    }

    // Apply saved Split/Tag config to engines
    FillLyric::TextSplitter::setBuiltinEnabled(appOptions->fillLyric()->builtinSplitterEnabled);
    FillLyric::TextSplitter::setCustomRules(appOptions->fillLyric()->customSplitterRules);
    FillLyric::TextSplitter::setRuleOrder(appOptions->fillLyric()->splitterOrder);
    FillLyric::TextTagger::setBuiltinEnabled(appOptions->fillLyric()->builtinTaggerEnabled);
    FillLyric::TextTagger::setCustomRules(appOptions->fillLyric()->customTaggerRules);
    FillLyric::TextTagger::setRuleOrder(appOptions->fillLyric()->taggerOrder);

    m_lyricTab->setParent(this);
    auto *form = setFormSource(QUrl(QStringLiteral("qrc:/ui/LyricDialogForm.qml")),
        {{"dialog", QVariant::fromValue(this)}, {"tabModel", QVariant::fromValue(&m_tabTitles)},
         {"controlFont", QGuiApplication::font()}});
    fillQuickPane(*m_lyricTab, *form->property("lyricPane").value<QQuickItem *>());
    connect(this, &QuickFormDialog::commandTriggered, this, [this](int id) {
        if (id == Accepted)
            accept();
        else
            reject();
    });
    connect(&sharedEditorQmlEngine(), &EditorQmlEngine::languageChanged, this, &LyricDialog::updateTranslations);
    connect(m_lyricTab, &FillLyric::LyricTab::shrinkWindowRight, this, [this] {
        m_lyricPreviewVisible = false;
        m_lyricCompactWidth = lyricCompactWidthFor(width());
        if (m_currentTab == kLyricTabIndex)
            shrinkWindowRight(m_lyricCompactWidth);
    });
    connect(m_lyricTab, &FillLyric::LyricTab::expandWindowRight, this, [this] {
        m_lyricPreviewVisible = true;
        if (m_currentTab == kLyricTabIndex)
            expandWindowRight();
    });

    connect(m_lyricTab, &FillLyric::LyricTab::modifyOptionSignal, this,
            &LyricDialog::_on_modifyOption);

    connect(clip, &QObject::destroyed, this, &LyricDialog::reject);
    connect(clip, &SingingClip::voiceContextChanged, this,
            [this](const VoiceContextChange &change) {
                // A new singer or refreshed route metadata invalidates the preview.
                // Speaker selection and mix weights do not affect its converter.
                if (isVisible() && change.before.singer != change.after.singer)
                    reject();
            });
}

LyricDialog::~LyricDialog() { setFormSource({}); }

QObject *LyricDialog::splitterPage() const { return m_splitterConfigTab; }
QObject *LyricDialog::taggerPage() const { return m_taggerConfigTab; }
QObject *LyricDialog::testPage() const { return m_ruleTestTab; }

void LyricDialog::updateTranslations() {
    setTitle(tr("Fill Lyric"));
    m_tabTitles.setStringList({tr("Lyric"), tr("Splitter"), tr("Tagger"), tr("Test"), tr("Help")});
    setCommands({{Accepted, tr("&Import"), QDialogButtonBox::AcceptRole, true},
                 {Rejected, tr("&Cancel"), QDialogButtonBox::RejectRole}});
}

void LyricDialog::ensureTabInitialized(const int index) {
    if (index == kSplitterTabIndex && !m_splitterConfigTab) {
        m_splitterConfigTab = new FillLyric::SplitterConfigTab(this);
        m_splitterConfigTab->loadFromOption(appOptions->fillLyric());
        connect(m_splitterConfigTab, &FillLyric::SplitterConfigTab::configChanged, m_lyricTab,
                [this] { m_lyricTab->setLangNotes(false); });
        connect(m_splitterConfigTab, &FillLyric::SplitterConfigTab::jumpToTestRequested, this,
                [this] { setCurrentTab(kRuleTestTabIndex); });
    } else if (index == kTaggerTabIndex && !m_taggerConfigTab) {
        m_taggerConfigTab = new FillLyric::TaggerConfigTab(this);
        m_taggerConfigTab->loadFromOption(appOptions->fillLyric());
        connect(m_taggerConfigTab, &FillLyric::TaggerConfigTab::configChanged, m_lyricTab,
                [this] { m_lyricTab->setLangNotes(false); });
        connect(m_taggerConfigTab, &FillLyric::TaggerConfigTab::jumpToTestRequested, this,
                [this] { setCurrentTab(kRuleTestTabIndex); });
    } else if (index == kRuleTestTabIndex && !m_ruleTestTab) {
        m_ruleTestTab = new FillLyric::RuleTestTab(this);

        connect(m_ruleTestTab, &FillLyric::RuleTestTab::jumpToSplitterRequested, this,
                [this] { setCurrentTab(kSplitterTabIndex); });
        connect(m_ruleTestTab, &FillLyric::RuleTestTab::jumpToTaggerRequested, this,
                [this] { setCurrentTab(kTaggerTabIndex); });
    } else {
        return;
    }
    emit pagesChanged();
}

void LyricDialog::setCurrentTab(const int index) {
    if (index == m_currentTab || index < 0 || index >= m_tabTitles.rowCount())
        return;
    m_currentTab = index;
    if (index == kLyricTabIndex) {
        if (m_lyricPreviewVisible)
            expandWindowRight();
        else
            shrinkWindowRight(m_lyricCompactWidth);
    } else {
        expandWindowRight();
    }

    ensureTabInitialized(index);
    emit currentTabChanged();
}

int LyricDialog::lyricCompactWidthFor(const int expandedWidth) const {
    const int contentWidth = expandedWidth - 24 - FillLyric::LyricTab::paneSpacing();
    const int totalStretch = kLyricBaseStretch + kLyricPreviewStretch;
    return qMax(kMinimumLyricCompactWidth,
                contentWidth * kLyricBaseStretch / totalStretch + kLyricCompactPadding);
}

void LyricDialog::setLangNotes() const {
    m_lyricTab->setLangNotes(false);
}

void LyricDialog::accept() {
    this->m_noteResult = exportLangNotes();
    QuickFormDialog::accept();
}

void LyricDialog::shrinkWindowRight(const int &newWidth) {
    resizeLyricWindow(*this, {newWidth, height()}, {300, 450});
}

void LyricDialog::expandWindowRight() {
    const auto size = screen()->availableSize();
    resizeLyricWindow(*this, {int(size.width() * 0.6), height()}, {720, 450});
}

LyricResult LyricDialog::noteResult() const {
    return m_noteResult;
}

LyricResult LyricDialog::exportLangNotes() const {
    const auto noteLists = m_lyricTab->exportLangNotes();

    const bool skipSlurRes = m_lyricTab->exportSkipSlur();

    QList<LangNote> result;
    for (const auto &langNotes : noteLists) {
        for (auto &langNote : langNotes) {
            result.append(langNote);
        }
    }
    return {result, skipSlurRes};
}

void LyricDialog::_on_modifyOption(const FillLyric::LyricTabConfig &config) {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return;
    const auto snapshot = runtime->settings().getSettings();
    if (!snapshot)
        return;
    auto settings = snapshot.get().fillLyric;
    settings.baseVisible = config.lyricBaseVisible;
    settings.extensionVisible = config.lyricExtVisible;
    settings.textEditFontSize = config.lyricBaseFontSize;
    settings.skipSlur = config.baseSkipSlur;
    settings.splitMode = config.splitMode;
    settings.viewFontSize = config.lyricExtFontSize;
    runtime->settings().updateFillLyric({}, settings);
}
