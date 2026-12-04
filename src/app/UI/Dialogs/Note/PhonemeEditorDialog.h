#ifndef DS_EDITOR_LITE_PHONEMEEDITORDIALOG_H
#define DS_EDITOR_LITE_PHONEMEEDITORDIALOG_H

#include <lite/ProjectModel/AppModel/Phonemes.h>
#include "UI/Dialogs/Base/OKCancelDialog.h"

#include <QList>
#include "Model/NoteDialog/PhonemeNameListModel.h"

class Note;

class PhonemeEditorDialog final : public OKCancelDialog {
    Q_OBJECT
    Q_PROPERTY(PhonemeNameListModel *phones READ phones CONSTANT)
    Q_PROPERTY(bool edited READ edited NOTIFY editedChanged)
    Q_PROPERTY(QStringList languageLabels READ languageLabels NOTIFY languageLabelsChanged)

public:
    explicit PhonemeEditorDialog(const Note *note, WindowDialogs::Owner parent = nullptr);
    [[nodiscard]] QList<PhonemeName> phonemeNames() const;
    [[nodiscard]] PhonemeNameListModel *phones() const { return m_phoneModelEdited; }
    [[nodiscard]] bool edited() const { return m_isPhoneEdited; }
    [[nodiscard]] QStringList languageLabels() const;
    Q_INVOKABLE void resetPhones();

signals:
    void editedChanged();
    void languageLabelsChanged();

protected:
    void changeEvent(QEvent *event) override;

private:
    [[nodiscard]] bool validatePhonemes() const;

    QList<PhonemeNameItemModel> m_originalPhones;
    PhonemeNameListModel *m_phoneModelEdited;
    bool m_isPhoneEdited = false;
};

#endif // DS_EDITOR_LITE_PHONEMEEDITORDIALOG_H
