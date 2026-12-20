#include "LyricInput.h"
#include "../TestSupport/WindowDialogs.h"
#include "Modules/FillLyric/Controls/CellList.h"
#include "Modules/FillLyric/Controls/LyricCell.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include <QPointer>
#include <QScopeGuard>

namespace LyricInput {
    QString commandLabel(bool importing) {
        return LyricDialog::tr(importing ? "&Import" : "&Cancel").remove(u'&');
    }

    bool canImport(LyricDialog &dialog) {
        auto *button = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(&dialog),
                                                   QAccessible::Button, commandLabel(true));
        return button && !button->state().disabled;
    }

    void answerPreviewQuestion(LyricDialog &owner, bool yes) {
        QPointer<MessageDialog> prompt;
        QTRY_VERIFY(prompt = TestSupport::visibleDialogForWindow<MessageDialog>(owner));
        const auto cleanup = qScopeGuard([&] {
            if (prompt && prompt->isVisible())
                prompt->reject();
        });
        QCOMPARE(prompt->modality(), Qt::WindowModal);
        auto label = QCoreApplication::translate("QPlatformTheme", yes ? "&Yes" : "&No");
        QVERIFY(TestSupport::clickDialogButton(*prompt, label.remove(u'&')));
        QTRY_VERIFY(!prompt || !prompt->isVisible());
        QTRY_VERIFY(owner.isActive());
    }

    void splitIntoPreview(LyricDialog &dialog, const QString &lyric, const int splitMode,
                          const bool singleWord) {
        auto *base = dialog.formItem();
        QVERIFY(base);
        auto *text = LyricInput::item(base, QStringLiteral("lyricInput"));
        auto *previewButton = LyricInput::item(base, QStringLiteral("lyricToPreview"));
        auto *mode = LyricInput::item(base, QStringLiteral("lyricSplitMode"));
        auto *splitters = LyricInput::item(base, QStringLiteral("lyricSplitters"));
        QVERIFY(text && previewButton && mode && splitters);
        LyricInput::choose(base, mode, splitMode);
        QCOMPARE(mode->property("currentIndex").toInt(), splitMode);
        QCOMPARE(splitters->isVisible(), splitMode == FillLyric::Custom);
        if (splitMode == FillLyric::Custom) {
            LyricInput::paste(base, splitters, QStringLiteral(";"));
            if (QTest::currentTestFailed())
                return;
        }
        const auto input =
            singleWord ? lyric
            : splitMode == FillLyric::ByChar
                ? QStringLiteral("la")
                : lyric +
                      (splitMode == FillLyric::Custom ? QStringLiteral(";") : QStringLiteral(" ")) +
                      lyric;
        LyricInput::paste(base, text, input);
        if (QTest::currentTestFailed())
            return;
        LyricInput::click(base, previewButton);
        if (QTest::currentTestFailed())
            return;
        answerPreviewQuestion(dialog, true);
        if (QTest::currentTestFailed())
            return;
        const auto result = dialog.exportLangNotes().langNotes;
        QCOMPARE(result.size(), singleWord ? 1 : 2);
        QCOMPARE(result.first().lyric,
                 splitMode == FillLyric::ByChar ? QStringLiteral("l") : lyric);
        if (splitMode != FillLyric::ByChar) {
            QVERIFY(!result.first().syllable.isEmpty());
            QVERIFY2(!result.first().g2pId.isEmpty() &&
                         result.first().g2pId != QLatin1String(kUnknownG2pId),
                     "Preview must contain a successful language-service result");
        }
        if (singleWord)
            return;
        QCOMPARE(result.at(1).lyric, splitMode == FillLyric::ByChar ? QStringLiteral("a") : lyric);

        auto *preview = dialog.findChild<FillLyric::LyricWrapView *>();
        QVERIFY(preview && preview->isVisible());
        QVERIFY(!preview->cellLists().isEmpty());
        auto *second = preview->cellLists().first()->m_cells.value(1);
        QVERIFY(second);
        const auto position = preview->mapContentToView(second->lyricRect().center());
        QVERIFY(preview->viewportRect().contains(position));
        const auto scenePos = preview->mapToScene(position).toPoint();
        auto *window = preview->window();
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, scenePos);
        QQuickItem *editor = nullptr;
        QTRY_VERIFY((editor = LyricInput::item(preview, QStringLiteral("lyricCellText"))) &&
                    editor->hasActiveFocus());
        LyricInput::paste(preview, editor, QStringLiteral("-"));
        QTest::keyClick(window, Qt::Key_Return);
        const auto output = dialog.exportLangNotes();
        QCOMPARE(output.langNotes.size(), 2);
        QCOMPARE(output.langNotes.at(1).lyric, QStringLiteral("-"));
    }
}
