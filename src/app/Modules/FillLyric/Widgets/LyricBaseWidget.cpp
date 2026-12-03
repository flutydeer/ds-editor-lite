#include "LyricBaseWidget.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include "Modules/FillLyric/Utils/LrcTools/LrcDecoder.h"
#include "Modules/FillLyric/Utils/SplitLyric.h"
#include "Utils/LanguageDisplayUtils.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <QCoreApplication>
#include <QQmlEngine>
#include <QQuickItem>

namespace FillLyric {
    static std::vector<std::string> toStdVector(const QStringList &qsl) {
        std::vector<std::string> v;
        v.reserve(static_cast<size_t>(qsl.size()));
        for (const auto &s : qsl) {
            const auto bytes = s.toUtf8();
            v.emplace_back(bytes.constData(), static_cast<size_t>(bytes.size()));
        }
        return v;
    }

    LyricBaseWidget::LyricBaseWidget(const LyricTabConfig &config,
                                     LyricLanguageContextPtr languageContext, QWidget *parent)
        : QQuickWidget(parent), m_languageContext(std::move(languageContext)),
          m_splitMode(config.splitMode), m_fontSize(std::max(9.0, config.lyricBaseFontSize)) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setFocusPolicy(Qt::StrongFocus);
        setResizeMode(QQuickWidget::SizeRootObjectToView);
        m_previewText = QCoreApplication::translate("LyricBaseWidget", "Lyric Prev");
        refreshLanguageCombo();
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &LyricBaseWidget::appearanceChanged);
        const auto refresh = [this] {
            setClearColor(
                ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
        };
        connect(this, &LyricBaseWidget::appearanceChanged, this, refresh);
        refresh();
        installEditorQuickIcons(*engine());
        setInitialProperties({
            {"editor",      QVariant::fromValue(this)},
            {"controlFont", font()                   }
        });
        setSource(QUrl(QStringLiteral("qrc:/ui/LyricInputForm.qml")));
        if (auto *form = rootObject())
            observeQuickWidgetOrigin(*this, *form,
                                     [form](QPointF pos) { form->setProperty("rootOrigin", pos); });
    }

    LyricBaseWidget::~LyricBaseWidget() {
        setSource({});
    }

    QVariantMap LyricBaseWidget::colors() const {
        QVariantMap colors;
        const auto *theme = ThemeManager::instance();
        for (const auto token : {"surface.window",
                                 "surface.panel",
                                 "surface.input",
                                 "surface.popup",
                                 "text.primary",
                                 "text.secondary",
                                 "text.accent",
                                 "accent.default",
                                 "accent.subtle",
                                 "control.fill.default",
                                 "control.fill.disabled",
                                 "control.fill.hover",
                                 "control.fill.pressed",
                                 "control.border.default",
                                 "control.border.focus",
                                 "control.foreground.default",
                                 "control.foreground.disabled",
                                 "control.foreground.pressed",
                                 "selection.fill",
                                 "selection.text",
                                 "selection.textFill",
                                 "border.strong",
                                 "checkBox.fill.unchecked",
                                 "checkBox.fill.uncheckedHover",
                                 "checkBox.fill.uncheckedPressed",
                                 "control.fill.checked",
                                 "control.fill.checkedHover",
                                 "control.fill.checkedPressed",
                                 "text.onAccent",
                                 "icon.primary"})
            colors.insert(QString::fromLatin1(token),
                          theme->semanticColor(QString::fromLatin1(token)));
        return colors;
    }

    std::vector<std::string> LyricBaseWidget::priorityLanguages() const {
        if (!m_languageContext)
            return {};
        return toStdVector(m_languageContext->priorityLanguages());
    }

    void LyricBaseWidget::setLyricText(const QString &text) {
        if (m_text == text)
            return;
        m_text = text;
        emit lyricTextChanged();
        updateCount();
    }

    void LyricBaseWidget::setSkipSlur(bool skip) {
        if (m_skipSlur == skip)
            return;
        m_skipSlur = skip;
        emit skipSlurChanged();
        if (m_languageContext && m_languageContext->refreshChoice(skip)) {
            m_previousLanguageChoice = m_languageContext->choice();
            m_previousChoiceIsExplicit = m_languageContext->choiceIsExplicit();
            emit languagesChanged();
        }
        emit modifyOption();
        emit splitOptionChanged();
    }

    void LyricBaseWidget::setSplitMode(int mode) {
        if (mode < Auto || mode > Custom || mode == m_splitMode)
            return;
        m_splitMode = mode;
        emit splitModeChanged();
        updateCount();
        emit modifyOption();
        emit splitOptionChanged();
    }

    void LyricBaseWidget::setSplitters(const QString &text) {
        if (m_splitters == text)
            return;
        m_splitters = text;
        emit splittersChanged();
        updateCount();
    }

    void LyricBaseWidget::zoomText(double step) {
        if (m_fontSize + step <= 0 || step == 0)
            return;
        m_fontSize += step;
        emit fontSizeChanged();
        emit modifyOption();
    }

    void LyricBaseWidget::setToTableVisible(bool visible) {
        if (m_toTableVisible == visible)
            return;
        m_toTableVisible = visible;
        emit controlsChanged();
    }

    void LyricBaseWidget::setLyricPrevText(const QString &text) {
        if (m_previewText == text)
            return;
        m_previewText = text;
        emit controlsChanged();
    }

    QString LyricBaseWidget::noteCount() const {
        return QCoreApplication::translate("LyricBaseWidget", "Note Count: %L1").arg(m_count);
    }

    void LyricBaseWidget::updateCount() {
        int count = 0;
        for (const auto &line : splitLyric(m_text))
            count += int(line.size());
        if (count == m_count)
            return;
        m_count = count;
        emit noteCountChanged();
    }

    void LyricBaseWidget::onBtnImportLrcClicked() {
        const QString fileName = WindowDialogs::getOpenFileName(
            this, QCoreApplication::translate("LyricBaseWidget", "Open Lrc File"), "",
            QCoreApplication::translate("LyricBaseWidget", "Lrc Files (*.lrc)"));
        if (fileName.isEmpty()) {
            return;
        }

        LrcTools::LrcDecoder decoder;
        if (!decoder.decode(fileName)) {
            WindowDialogs::warning(
                this, QCoreApplication::translate("LyricBaseWidget", "Error"),
                QCoreApplication::translate("LyricBaseWidget", "Failed to decode lrc file."));
            return;
        }

        const auto lyrics = decoder.dumpLyrics();
        setLyricText(lyrics.join("\n"));
    }

    QList<QList<LangNote>> LyricBaseWidget::splitLyric(const QString &lyric) const {
        const auto splitType = static_cast<SplitType>(m_splitMode);

        QList<QList<LangNote>> splitNotes;
        if (splitType == Auto) {
            splitNotes = LyricSplitter::splitAuto(lyric, priorityLanguages());
        } else if (splitType == ByChar) {
            splitNotes = LyricSplitter::splitByChar(lyric, priorityLanguages());
        } else if (splitType == Custom) {
            splitNotes =
                LyricSplitter::splitCustom(lyric, m_splitters.split(' '), priorityLanguages());
        }

        return splitNotes;
    }

    void LyricBaseWidget::refreshLanguageCombo() {
        m_languageIds = {QString{}};
        m_languages = {QCoreApplication::translate("LyricBaseWidget", "Auto Detect")};
        if (m_languageContext) {
            for (const auto &language : m_languageContext->selectableLanguages()) {
                if (!language.isEmpty() && !m_languageIds.contains(language)) {
                    m_languageIds.append(language);
                    m_languages.append(LanguageDisplayUtils::displayName(language));
                }
            }
            m_previousLanguageChoice = m_languageContext->choice();
            m_previousChoiceIsExplicit = m_languageContext->choiceIsExplicit();
        }
        emit languagesChanged();
    }

    int LyricBaseWidget::languageIndex() const {
        return m_languageContext ? qMax(0, int(m_languageIds.indexOf(m_languageContext->choice())))
                                 : 0;
    }

    void LyricBaseWidget::chooseLanguage(int index) {
        if (!m_languageContext || index < 0 || index >= m_languageIds.size() ||
            index == languageIndex())
            return;
        m_previousLanguageChoice = m_languageContext->choice();
        m_previousChoiceIsExplicit = m_languageContext->choiceIsExplicit();
        m_languageContext->setChoice(m_languageIds[index]);
        emit languagesChanged();
        emit languageChoiceChanged();
        emit modifyOption();
    }

    void LyricBaseWidget::revertLanguageChoice() {
        if (!m_languageContext)
            return;
        m_languageContext->restoreChoice(m_previousLanguageChoice, m_previousChoiceIsExplicit);
        emit languagesChanged();
    }
}
