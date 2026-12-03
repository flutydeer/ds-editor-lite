#ifndef LYRIC_TAB_WIDGETS_LYRIC_BASE_WIDGET_H
#define LYRIC_TAB_WIDGETS_LYRIC_BASE_WIDGET_H

#include <QQuickWidget>
#include <QVariantMap>
#include "Modules/FillLyric/LangCommon.h"
#include "Modules/FillLyric/LyricTabConfig.h"
#include "Modules/FillLyric/Utils/LyricLanguageContext.h"

namespace FillLyric {
    enum SplitType { Auto, ByChar, Custom };

    class LyricBaseWidget final : public QQuickWidget {
        Q_OBJECT
        Q_PROPERTY(QString lyricText READ lyricText WRITE setLyricText NOTIFY lyricTextChanged)
        Q_PROPERTY(QString noteCount READ noteCount NOTIFY noteCountChanged)
        Q_PROPERTY(double fontSize READ fontSize NOTIFY fontSizeChanged)
        Q_PROPERTY(bool skipSlur READ skipSlur WRITE setSkipSlur NOTIFY skipSlurChanged)
        Q_PROPERTY(int splitMode READ splitMode WRITE setSplitMode NOTIFY splitModeChanged)
        Q_PROPERTY(QString splitters READ splitters WRITE setSplitters NOTIFY splittersChanged)
        Q_PROPERTY(QStringList languages READ languages NOTIFY languagesChanged)
        Q_PROPERTY(QStringList languageIds READ languageIds NOTIFY languagesChanged)
        Q_PROPERTY(int languageIndex READ languageIndex NOTIFY languagesChanged)
        Q_PROPERTY(bool toTableVisible READ toTableVisible NOTIFY controlsChanged)
        Q_PROPERTY(QString previewText READ previewText NOTIFY controlsChanged)
        Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)

    public:
        explicit LyricBaseWidget(const LyricTabConfig &config,
                                 LyricLanguageContextPtr languageContext,
                                 QWidget *parent = nullptr);
        ~LyricBaseWidget() override;

        QString lyricText() const {
            return m_text;
        }

        void setLyricText(const QString &text);

        bool skipSlur() const {
            return m_skipSlur;
        }

        void setSkipSlur(bool skip);

        int splitMode() const {
            return m_splitMode;
        }

        void setSplitMode(int mode);

        QString splitters() const {
            return m_splitters;
        }

        void setSplitters(const QString &text);

        double fontSize() const {
            return m_fontSize;
        }

        QString noteCount() const;

        bool toTableVisible() const {
            return m_toTableVisible;
        }

        QString previewText() const {
            return m_previewText;
        }

        QStringList languages() const {
            return m_languages;
        }

        QStringList languageIds() const {
            return m_languageIds;
        }

        int languageIndex() const;
        QVariantMap colors() const;
        void setToTableVisible(bool visible);
        void setLyricPrevText(const QString &text);
        QList<QList<LangNote>> splitLyric(const QString &lyric) const;
        void refreshLanguageCombo();
        void revertLanguageChoice();
        Q_INVOKABLE void chooseLanguage(int index);
        Q_INVOKABLE void zoomText(double step);
    signals:
        void modifyOption() const;
        void splitOptionChanged() const;
        void languageChoiceChanged();
        void reReadNoteRequested();
        void toTableRequested();
        void lyricPrevRequested();
        void lyricTextChanged();
        void noteCountChanged();
        void fontSizeChanged();
        void skipSlurChanged();
        void splitModeChanged();
        void splittersChanged();
        void languagesChanged();
        void controlsChanged();
        void appearanceChanged();
    public slots:
        void onBtnImportLrcClicked();

    private:
        std::vector<std::string> priorityLanguages() const;
        void updateCount();

        LyricLanguageContextPtr m_languageContext;
        QString m_previousLanguageChoice;
        bool m_previousChoiceIsExplicit = false;
        QStringList m_languageIds;
        QStringList m_languages;
        QString m_text;
        QString m_splitters;
        QString m_previewText;
        int m_count = 0;
        int m_splitMode = Auto;
        double m_fontSize = 11;
        bool m_skipSlur = false;
        bool m_toTableVisible = true;
    };
}

#endif
