#include "EditorInteraction.h"

#include <QCoreApplication>

namespace {
    struct CommandDefinition {
        EditorInteraction::Command command;
        const char *text;
        const char *iconResource;
        QList<QKeySequence> shortcuts;
    };

    const QList<CommandDefinition> &definitions() {
        using EditorInteraction::Command;
        static const QList<CommandDefinition> list{
            {Command::Cut, QT_TRANSLATE_NOOP("EditorInteraction", "Cu&t"),
             ":/svg/icons/cut_16_regular.svg", {QKeySequence(QKeySequence::Cut)}},
            {Command::Copy, QT_TRANSLATE_NOOP("EditorInteraction", "&Copy"),
             ":/svg/icons/copy_16_regular.svg", {QKeySequence(QKeySequence::Copy)}},
            {Command::Paste, QT_TRANSLATE_NOOP("EditorInteraction", "&Paste"),
             ":/svg/icons/clipboard_paste_16_regular.svg",
             {QKeySequence(QKeySequence::Paste)}},
            {Command::SelectAll, QT_TRANSLATE_NOOP("EditorInteraction", "Select &all"),
             ":/svg/icons/select_all_on_16_regular.svg",
             {QKeySequence(QKeySequence::SelectAll)}},
            {Command::DeleteSelection, QT_TRANSLATE_NOOP("EditorInteraction", "&Delete"),
             ":/svg/icons/delete_16_regular.svg",
             {QKeySequence(QKeySequence::Delete), QKeySequence(Qt::Key_Backspace)}},
            // TODO: add the project-file icon when it is available again.
            {Command::FillLyrics, QT_TRANSLATE_NOOP("EditorInteraction", "Fill lyrics..."), "",
             {QKeySequence("Ctrl+L")}},
            {Command::SearchLyrics, QT_TRANSLATE_NOOP("EditorInteraction", "Search lyrics..."),
             ":/svg/icons/search_16_regular.svg", {QKeySequence("Ctrl+F")}},
        };
        return list;
    }

    const CommandDefinition &definitionFor(const EditorInteraction::Command command) {
        for (const auto &definition : definitions())
            if (definition.command == command)
                return definition;
        Q_UNREACHABLE();
        return definitions().first();
    }
}

namespace EditorInteraction {
    const QList<Command> &commands() {
        static const QList<Command> list = [] {
            QList<Command> result;
            result.reserve(definitions().size());
            for (const auto &definition : definitions())
                result.append(definition.command);
            return result;
        }();
        return list;
    }

    QString commandText(const Command command) {
        return QCoreApplication::translate("EditorInteraction", definitionFor(command).text);
    }

    QString commandIconResource(const Command command) {
        return QString::fromLatin1(definitionFor(command).iconResource);
    }

    QList<QKeySequence> commandShortcuts(const Command command) {
        return definitionFor(command).shortcuts;
    }
}
