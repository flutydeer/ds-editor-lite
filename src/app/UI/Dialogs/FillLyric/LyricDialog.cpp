#include "LyricDialog.h"
#include "UI/Views/Common/SegmentedTabBar.h"
#include <QStackedWidget>
#include <QVBoxLayout>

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
#include <lite/GUI/Controls/AccentButton.h>

#include <QKeyEvent>
#include <QScreen>
#include <QStyle>

namespace {
    constexpr int kLyricTabIndex = 0;
    constexpr int kSplitterTabIndex = 1;
    constexpr int kTaggerTabIndex = 2;
    constexpr int kRuleTestTabIndex = 3;
    constexpr int kLyricBaseStretch = 1;
    constexpr int kLyricPreviewStretch = 2;
    constexpr int kLyricCompactPadding = 20;
    constexpr int kMinimumLyricCompactWidth = 300;
}

LyricDialog::LyricDialog(SingingClip *clip, QList<Note *> note, SingerIdentifier singer,
                         FillLyric::LyricLanguageContextPtr languageContext, WindowDialogs::Owner parent)
    : Dialog(parent), m_clip(clip), m_notes(std::move(note)) {
    setProjectModal();
    setMinimumSize(720, 450);
    setWindowTitle(tr("Fill Lyric"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);

    const auto size = QApplication::primaryScreen()->availableSize();
    resize(static_cast<int>(size.width() * 0.6), static_cast<int>(size.height() * 0.6));

    noteToPhonic();

    m_tabs = new SegmentedTabBar(body());
    m_tabs->setObjectName(QStringLiteral("lyricTabs"));
    m_tabs->setFixedHeight(28);
    m_pages = new QStackedWidget(body());
    m_pages->setObjectName(QStringLiteral("lyricPages"));

    const bool lyricExtVisible = appOptions->fillLyric()->extVisible;
    m_lyricPreviewVisible = lyricExtVisible;

    m_dialogLanguageContext = std::move(languageContext);
    m_lyricWidget = new FillLyric::LyricTab(
        m_langNotes, std::move(singer), SynthrtEngine::instance().languageService(),
        m_dialogLanguageContext,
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

    m_btnOk = new AccentButton(tr("&Import"), this);
    setPositiveButton(m_btnOk);
    m_btnCancel = new Button(tr("&Cancel"), this);
    setNegativeButton(m_btnCancel);

    m_splitterConfigPage = new QWidget(m_pages);
    m_taggerConfigPage = new QWidget(m_pages);
    m_ruleTestPage = new QWidget(m_pages);

    const auto addPage = [this](QWidget *page, const QString &title) {
        m_tabs->addTab(title);
        m_pages->addWidget(page);
    };
    addPage(m_lyricWidget, tr("Lyric"));
    addPage(m_splitterConfigPage, tr("Splitter"));
    addPage(m_taggerConfigPage, tr("Tagger"));
    addPage(m_ruleTestPage, tr("Test"));
    addPage(new QWidget(m_pages), tr("Help"));
    auto *layout = new QVBoxLayout(body());
    layout->setContentsMargins({});
    layout->setSpacing(0);
    auto *tabRow = new QHBoxLayout;
    tabRow->setContentsMargins(0, 0, 2, 0);
    tabRow->addWidget(m_tabs, 0, Qt::AlignHCenter);
    layout->addLayout(tabRow);
    layout->addWidget(m_pages, 1);

    connect(m_btnOk, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_btnCancel, &QPushButton::clicked, this, &QDialog::reject);

    connect(m_lyricWidget, &FillLyric::LyricTab::shrinkWindowRight, this, [this] {
        m_lyricPreviewVisible = false;
        m_lyricCompactWidth = lyricCompactWidthFor(width());
        if (m_tabs->currentIndex() == kLyricTabIndex)
            shrinkWindowRight(m_lyricCompactWidth);
    });
    connect(m_lyricWidget, &FillLyric::LyricTab::expandWindowRight, this, [this] {
        m_lyricPreviewVisible = true;
        if (m_tabs->currentIndex() == kLyricTabIndex)
            expandWindowRight();
    });

    connect(m_lyricWidget, &FillLyric::LyricTab::modifyOptionSignal, this,
            &LyricDialog::_on_modifyOption);

    connect(m_tabs, &SegmentedTabBar::currentChanged, this, &LyricDialog::onCurrentTabChanged);
    connect(m_clip, &SingingClip::voiceContextChanged, this,
            [this](const VoiceContextChange &change) {
                // A new singer or refreshed route metadata invalidates the preview.
                // Speaker selection and mix weights do not affect its converter.
                if (isVisible() && change.before.singer != change.after.singer)
                    reject();
            });
}

LyricDialog::~LyricDialog() = default;

void LyricDialog::ensureTabInitialized(const int index) {
    if (index == kSplitterTabIndex && !m_splitterConfigTab) {
        auto *layout = new QVBoxLayout(m_splitterConfigPage);
        layout->setContentsMargins({});
        m_splitterConfigTab = new FillLyric::SplitterConfigTab(m_splitterConfigPage);
        m_splitterConfigTab->loadFromOption(appOptions->fillLyric());
        layout->addWidget(m_splitterConfigTab);

        connect(m_splitterConfigTab, &FillLyric::SplitterConfigTab::configChanged, m_lyricWidget,
                [this] { m_lyricWidget->setLangNotes(false); });
        connect(m_splitterConfigTab, &FillLyric::SplitterConfigTab::jumpToTestRequested, this,
                [this] { m_tabs->setCurrentIndex(kRuleTestTabIndex); });
    } else if (index == kTaggerTabIndex && !m_taggerConfigTab) {
        auto *layout = new QVBoxLayout(m_taggerConfigPage);
        layout->setContentsMargins({});
        m_taggerConfigTab = new FillLyric::TaggerConfigTab(m_taggerConfigPage);
        m_taggerConfigTab->loadFromOption(appOptions->fillLyric());
        layout->addWidget(m_taggerConfigTab);

        connect(m_taggerConfigTab, &FillLyric::TaggerConfigTab::configChanged, m_lyricWidget,
                [this] { m_lyricWidget->setLangNotes(false); });
        connect(m_taggerConfigTab, &FillLyric::TaggerConfigTab::jumpToTestRequested, this,
                [this] { m_tabs->setCurrentIndex(kRuleTestTabIndex); });
    } else if (index == kRuleTestTabIndex && !m_ruleTestTab) {
        auto *layout = new QVBoxLayout(m_ruleTestPage);
        layout->setContentsMargins({});
        m_ruleTestTab = new FillLyric::RuleTestTab(m_ruleTestPage);
        layout->addWidget(m_ruleTestTab);

        connect(m_ruleTestTab, &FillLyric::RuleTestTab::jumpToSplitterRequested, this,
                [this] { m_tabs->setCurrentIndex(kSplitterTabIndex); });
        connect(m_ruleTestTab, &FillLyric::RuleTestTab::jumpToTaggerRequested, this,
                [this] { m_tabs->setCurrentIndex(kTaggerTabIndex); });
    } else {
        return;
    }
}

void LyricDialog::onCurrentTabChanged(const int index) {
    m_pages->setCurrentIndex(index);
    if (index == kLyricTabIndex) {
        if (m_lyricPreviewVisible)
            expandWindowRight();
        else
            shrinkWindowRight(m_lyricCompactWidth);
    } else {
        expandWindowRight();
    }

    ensureTabInitialized(index);
}

int LyricDialog::lyricCompactWidthFor(const int expandedWidth) const {
    const auto bodyMargins = body()->contentsMargins();
    const int layoutSpacing =
        qMax(0, m_lyricWidget->style()->pixelMetric(QStyle::PM_LayoutHorizontalSpacing, nullptr,
                                                    m_lyricWidget));
    const int contentWidth =
        expandedWidth - bodyMargins.left() - bodyMargins.right() - layoutSpacing;
    const int totalStretch = kLyricBaseStretch + kLyricPreviewStretch;
    return qMax(kMinimumLyricCompactWidth,
                contentWidth * kLyricBaseStretch / totalStretch + kLyricCompactPadding);
}

void LyricDialog::setLangNotes() const {
    m_lyricWidget->setLangNotes(false);
}

void LyricDialog::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return)
        return;
    QDialog::keyPressEvent(event);
}

void LyricDialog::accept() {
    this->m_noteResult = exportLangNotes();
    Dialog::accept();
}

void LyricDialog::noteToPhonic() {
    const auto singerInfo = m_clip->singerInfo();
    for (const auto note : m_notes) {
        auto langNote = LangNote(note->lyric());
        langNote.syllable = note->pronunciation().original;
        langNote.syllableRevised = note->pronunciation().edited;
        langNote.candidates = note->pronCandidates();
        // The fill-lyric layer uses "unknown" for a token whose language is not
        // identified yet, so an unspecified note enters the dialog that way.
        langNote.language = note->language().isEmpty() ? QStringLiteral("unknown")
                                                       : note->language();
        langNote.g2pId = singerInfo.g2pId(note->resolvedLanguage());

        if (note->isSlur())
            langNote.g2pId = kSlurLyric;

        m_langNotes.append(langNote);
    }
}

void LyricDialog::shrinkWindowRight(const int &newWidth) {
    setMinimumSize(300, 450);
    resize(newWidth, height());
}

void LyricDialog::expandWindowRight() {
    setMinimumSize(720, 450);
    const auto size = QApplication::primaryScreen()->availableSize();
    resize(static_cast<int>(size.width() * 0.6), height());
}

LyricResult LyricDialog::noteResult() const {
    return m_noteResult;
}

LyricResult LyricDialog::exportLangNotes() const {
    const auto noteLists = m_lyricWidget->exportLangNotes();

    const bool skipSlurRes = m_lyricWidget->exportSkipSlur();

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
