#include "LyricInputItem.h"
#include "LyricStyle.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include "Modules/FillLyric/Utils/LrcTools/LrcDecoder.h"
#include "Modules/FillLyric/Utils/SplitLyric.h"
#include "Utils/LanguageDisplayUtils.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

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

    LyricInputItem::LyricInputItem(const LyricTabConfig &config,
                                     LyricLanguageContextPtr languageContext, QQuickItem *parent)
        : QQuickItem(parent),
          m_languageContext(std::move(languageContext)),
          m_splitMode(config.splitMode), m_fontSize(std::max(9.0, config.lyricBaseFontSize)) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        m_previewText = QCoreApplication::translate("LyricInputItem", "Lyric Prev");
        refreshLanguageCombo();
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &LyricInputItem::appearanceChanged);
        auto &engine = sharedEditorQmlEngine();
        installEditorQuickIcons(engine);
        auto *form = createEditorSceneItem(engine, *this, QUrl(QStringLiteral("qrc:/ui/LyricInputForm.qml")),
            {{"editor", QVariant::fromValue(this)}, {"controlFont", QGuiApplication::font()},
             {"optionIconColor", QGuiApplication::palette().color(QPalette::ButtonText)}});
        const auto fitTools = [this, form] { setImplicitWidth(qCeil(form->implicitWidth())); };
        connect(form, &QQuickItem::implicitWidthChanged, this, fitTools);
        connect(&engine, &EditorQmlEngine::interfaceFontChanged, form,
                [form] { form->setProperty("controlFont", QGuiApplication::font()); });
        fitTools();
    }

    LyricInputItem::~LyricInputItem() {
        qDeleteAll(childItems());
    }

    QVariantMap LyricInputItem::colors() const {
        return lyricControlColors();
    }

    std::vector<std::string> LyricInputItem::priorityLanguages() const {
        if (!m_languageContext)
            return {};
        return toStdVector(m_languageContext->priorityLanguages());
    }

    void LyricInputItem::setLyricText(const QString &text) {
        if (m_text == text)
            return;
        m_text = text;
        emit lyricTextChanged();
        updateCount();
    }

    void LyricInputItem::setSkipSlur(bool skip) {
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

    void LyricInputItem::setSplitMode(int mode) {
        if (mode < Auto || mode > Custom || mode == m_splitMode)
            return;
        m_splitMode = mode;
        emit splitModeChanged();
        updateCount();
        emit modifyOption();
        emit splitOptionChanged();
    }

    void LyricInputItem::setSplitters(const QString &text) {
        if (m_splitters == text)
            return;
        m_splitters = text;
        emit splittersChanged();
        updateCount();
    }

    void LyricInputItem::zoomText(double step) {
        if (m_fontSize + step <= 0 || step == 0)
            return;
        m_fontSize += step;
        emit fontSizeChanged();
        emit modifyOption();
    }

    void LyricInputItem::setToTableVisible(bool visible) {
        if (m_toTableVisible == visible)
            return;
        m_toTableVisible = visible;
        emit controlsChanged();
    }

    void LyricInputItem::setLyricPrevText(const QString &text) {
        if (m_previewText == text)
            return;
        m_previewText = text;
        emit controlsChanged();
    }

    QString LyricInputItem::noteCount() const {
        return QCoreApplication::translate("LyricInputItem", "Note Count: %L1").arg(m_count);
    }

    void LyricInputItem::updateCount() {
        int count = 0;
        for (const auto &line : splitLyric(m_text))
            count += int(line.size());
        if (count == m_count)
            return;
        m_count = count;
        emit noteCountChanged();
    }

    void LyricInputItem::onBtnImportLrcClicked() {
        WindowDialogs::chooseFiles(window(), WindowDialogs::FileMode::OpenFile,
            QCoreApplication::translate("LyricInputItem", "Open Lrc File"), {},
            QCoreApplication::translate("LyricInputItem", "Lrc Files (*.lrc)"),
            [item = QPointer(this)](const auto &selection) {
                if (item && !selection.paths.isEmpty())
                    item->readLrc(selection.paths.first());
            });
    }

    void LyricInputItem::readLrc(const QString &fileName) {
        LrcTools::LrcDecoder decoder;
        if (!decoder.decode(fileName)) {
            auto *warning = new MessageDialog(QCoreApplication::translate("LyricInputItem", "Error"),
                QCoreApplication::translate("LyricInputItem", "Failed to decode lrc file."), window());
            warning->setModality(Qt::WindowModal);
            warning->addButton(QCoreApplication::translate("QPlatformTheme", "OK"), 0, QDialogButtonBox::AcceptRole);
            connect(warning, &QuickDialogWindow::closed, warning, &QObject::deleteLater);
            warning->show();
            return;
        }

        const auto lyrics = decoder.dumpLyrics();
        setLyricText(lyrics.join("\n"));
    }

    QList<QList<LangNote>> LyricInputItem::splitLyric(const QString &lyric) const {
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

    void LyricInputItem::refreshLanguageCombo() {
        m_languageIds = {QString{}};
        m_languages = {QCoreApplication::translate("LyricInputItem", "Auto Detect")};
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

    int LyricInputItem::languageIndex() const {
        return m_languageContext ? qMax(0, int(m_languageIds.indexOf(m_languageContext->choice())))
                                 : 0;
    }

    void LyricInputItem::chooseLanguage(int index) {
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

    void LyricInputItem::revertLanguageChoice() {
        if (!m_languageContext)
            return;
        m_languageContext->restoreChoice(m_previousLanguageChoice, m_previousChoiceIsExplicit);
        emit languagesChanged();
    }
}
