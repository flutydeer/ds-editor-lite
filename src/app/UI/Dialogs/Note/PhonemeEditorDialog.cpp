#include "PhonemeEditorDialog.h"

#include <lite/ProjectModel/AppModel/Note.h>
#include "Global/AppGlobal.h"
#include "UI/Utils/QuickIconProvider.h"
#include "Utils/LanguageDisplayUtils.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/Support/Linq.h>

#include <QEvent>
#include <QQuickWidget>
#include <QVBoxLayout>

PhonemeEditorDialog::PhonemeEditorDialog(const Note *note, QWidget *parent)
    : OKCancelDialog(parent), m_phoneModelEdited(new PhonemeNameListModel(this)) {
    setWindowTitle(tr("Edit Phonemes - %1").arg(note->lyric()));
    setFocusPolicy(Qt::ClickFocus);
    setProjectModal();

    const auto sequence = note->phonemes().nameSeq;
    const auto rowFor = [](const PhonemeName &phone) {
        return PhonemeNameItemModel(phone.language, phone.name, phone.isOnset);
    };
    m_originalPhones = Linq::selectMany(sequence.original, rowFor);
    m_isPhoneEdited = sequence.isEdited();
    m_phoneModelEdited->setItems(
        m_isPhoneEdited ? Linq::selectMany(sequence.edited, rowFor) : m_originalPhones);
    const auto markEdited = [this] {
        if (!m_isPhoneEdited) {
            m_isPhoneEdited = true;
            emit editedChanged();
        }
    };
    connect(m_phoneModelEdited, &QAbstractItemModel::dataChanged, this, markEdited);
    connect(m_phoneModelEdited, &QAbstractItemModel::rowsInserted, this, markEdited);
    connect(m_phoneModelEdited, &QAbstractItemModel::rowsRemoved, this, markEdited);

    auto *view = new QQuickWidget(body());
    view->setObjectName(QStringLiteral("phonemeForm"));
    view->setFocusPolicy(Qt::StrongFocus);
    view->setClearColor(Qt::transparent);
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setMinimumWidth(400);
    installEditorQuickIcons(*view->engine());
    auto *layout = new QVBoxLayout(body());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(view);
    view->setInitialProperties({
        {"controller", QVariant::fromValue(this)}, {"controlFont", font()},
        {"noteLanguage", note->language()}, {"languageCodes", AppGlobal::languageNames},
        {"formSpacing", layout->spacing()}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/PhonemeForm.qml")));

    connect(okButton(), &AccentButton::clicked, this, [this] {
        if (validatePhonemes())
            accept();
    });
    connect(cancelButton(), &Button::clicked, this, &Dialog::reject);
}

QStringList PhonemeEditorDialog::languageLabels() const {
    return Linq::selectMany(AppGlobal::languageNames, LanguageDisplayUtils::displayName);
}

void PhonemeEditorDialog::changeEvent(QEvent *event) {
    OKCancelDialog::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        emit languageLabelsChanged();
}

void PhonemeEditorDialog::resetPhones() {
    // The original names can be empty while inference regenerates them.
    m_phoneModelEdited->setItems(m_originalPhones);
    m_isPhoneEdited = false;
    emit editedChanged();
}

QList<PhonemeName> PhonemeEditorDialog::phonemeNames() const {
    if (!m_isPhoneEdited)
        return {};

    return Linq::selectMany(m_phoneModelEdited->items(), [](const PhonemeNameItemModel &item) {
        PhonemeName name;
        name.language = item.language();
        name.name = item.name().trimmed();
        name.isOnset = item.isOnset();
        return name;
    });
}

bool PhonemeEditorDialog::validatePhonemes() const {
    if (!m_isPhoneEdited)
        return true;

    if (m_phoneModelEdited->items().isEmpty()) {
        Toast::show(tr("Please add phonemes"));
        return false;
    }

    for (const auto &item : m_phoneModelEdited->items()) {
        if (item.language().isEmpty() || item.name().isEmpty()) {
            Toast::show(tr("Please fill in name for all phonemes"));
            return false;
        }
    }

    bool hasOnset = false;
    for (const auto &item : m_phoneModelEdited->items()) {
        if (item.isOnset()) {
            hasOnset = true;
            break;
        }
    }
    if (!hasOnset) {
        Toast::show(tr("At least one phoneme must be set as onset"));
        return false;
    }
    return true;
}
