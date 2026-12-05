#include "SpeakerMixDialog.h"
#include "SpeakerMixBar.h"
#include "SpeakerMixList.h"
#include "UI/Dialogs/Base/PresetPrompt.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QEvent>
#include <QGuiApplication>
#include <QQuickItem>
#include <QSet>
#include <utility>

using namespace SpeakerMixModel;

SpeakerMixDialog::SpeakerMixDialog(const SingerInfo &singerInfo, const SpeakerMixData &mixData,
                                   WindowDialogs::Owner parent)
    : OKCancelDialog(parent), m_singerInfo(singerInfo) {
    setTitle(tr("Speaker Mix"));
    setHeading(tr("Speaker Mix"));
    setMinimumSize(QSize(480, 312));
    resize(minimumSize());

    for (const auto &speaker : singerInfo.speakers())
        m_speakerIds.append(speaker.id());
    auto *bar = new SpeakerMixBar;
    m_mixList = new SpeakerMixList(singerInfo.speakers(), *bar, this);
    applySpeakerMixDataToUi(mixData);
    reloadPresets(mixData.sourcePresetId);

    connect(this, &QuickFormDialog::dialogColorsChanged, this,
            &SpeakerMixDialog::appearanceChanged);
    auto *form = setFormSource(QUrl(QStringLiteral("qrc:/ui/SpeakerMixForm.qml")),
                               {{"editor", QVariant::fromValue(this)},
                                {"sources", QVariant::fromValue(m_mixList)},
                                {"controlFont", QGuiApplication::font()},
                                {"rootOrigin", QPointF{}}});
    auto *slot = form->property("mixBarSlot").value<QQuickItem *>();
    bar->setParent(slot);
    bar->setParentItem(slot);
    const auto resizeBar = [bar, slot] { bar->setSize(slot->size()); };
    connect(slot, &QQuickItem::widthChanged, bar, resizeBar);
    connect(slot, &QQuickItem::heightChanged, bar, resizeBar);
    resizeBar();
    fitToForm();
}

SpeakerMixDialog::~SpeakerMixDialog() {
    if (m_prompt)
        m_prompt->close();
    setFormSource({});
}

bool SpeakerMixDialog::event(QEvent *event) {
    if (event->type() == QEvent::TouchCancel)
        emit sourceDragCanceled();
    return OKCancelDialog::event(event);
}

void SpeakerMixDialog::hideEvent(QHideEvent *event) {
    if (m_prompt) {
        m_prompt.clear();
        updatePromptCommands(true);
    }
    OKCancelDialog::hideEvent(event);
}

void SpeakerMixDialog::accept() {
    if (!okEnabled())
        return;
    m_result = buildCurrentSpeakerMixData();
    OKCancelDialog::accept();
}

QVariantMap SpeakerMixDialog::mixColors() const {
    auto colors = dialogColors();
    const auto *theme = ThemeManager::instance();
    for (const auto token : {"icon.primary", "control.border.checked", "accent.subtle",
                             "speakerMix.position.fill", "speakerMix.position.text",
                             "speakerMix.position.border", "speakerMix.dividerDragging"})
        colors.insert(QString::fromLatin1(token), theme->semanticColor(QString::fromLatin1(token)));
    return colors;
}

SpeakerMixData SpeakerMixDialog::speakerMixData() const {
    return m_result;
}

void SpeakerMixDialog::applySpeakerMixDataToUi(const SpeakerMixData &mix) {
    QStringList selected;
    QList<int> indexes;
    if (mix.mode != SingerSourceMode::Single) {
        for (int i = 0; i < mix.sources.size(); ++i) {
            const auto id = mix.sources[i].speaker.id();
            if (m_speakerIds.contains(id) && !selected.contains(id)) {
                selected.append(id);
                indexes.append(i);
            }
        }
    }
    if (selected.size() < 2) {
        m_mixList->setSpeakers(m_speakerIds);
        return;
    }
    m_mixList->setSpeakers(selected);
    auto weights = mix.fixedWeights;
    if (weights.size() != mix.sources.size() - 1 && !mix.dynamicKeyframes.isEmpty())
        weights = mix.dynamicKeyframes.first().weights;
    if (weights.size() != mix.sources.size() - 1) {
        m_mixList->setDoubleValues(QVector<double>(selected.size(), 100.0 / selected.size()));
        return;
    }
    const auto full = fullWeightsFromExplicitWeights(weights);
    QVector<double> available;
    available.reserve(selected.size());
    for (const auto index : indexes)
        available.append(full.value(index));
    auto percentages = normalizeSpeakerMixFullWeights(available, available.size());
    for (auto &weight : percentages)
        weight *= 100.0;
    m_mixList->setDoubleValues(percentages);
}

void SpeakerMixDialog::reloadPresets(const QString &selectedId) {
    m_presetIds = {QString{}};
    m_presetNames = {tr("Init Preset")};
    for (const auto &preset : SpeakerMixPresetStore::presetsForSinger(m_singerInfo)) {
        m_presetIds.append(preset.id);
        m_presetNames.append(preset.name);
    }
    m_currentPresetId = m_presetIds.contains(selectedId) ? selectedId : QString{};
    emit presetsChanged();
}

bool SpeakerMixDialog::applyPresetToUi(const QString &presetId) {
    const auto preset = SpeakerMixPresetStore::findPreset(presetId);
    if (!preset || preset->singerIdentifier() != m_singerInfo.identifier())
        return false;

    SpeakerMixData data;
    data.mode = SingerSourceMode::FixedMix;
    data.sources = preset->sources;
    data.fixedWeights = preset->fixedWeights;
    QSet<QString> available;
    for (const auto &source : data.sources) {
        const auto id = source.speaker.id();
        if (m_speakerIds.contains(id))
            available.insert(id);
    }
    if (available.size() < 2) {
        Toast::show(tr("Preset speakers are unavailable"));
        return false;
    }

    applySpeakerMixDataToUi(data);
    return true;
}

SpeakerMixData SpeakerMixDialog::buildCurrentSpeakerMixData() const {
    SpeakerMixData data;
    data.mode = SingerSourceMode::FixedMix;
    const auto labels = m_mixList->getLabels();
    for (const auto &label : labels) {
        auto speaker = speakerById(label);
        if (!speaker.isEmpty())
            data.sources.append({speaker});
    }
    data.fixedWeights = explicitWeightsFromFullWeights(currentFullWeights());
    data = normalizeSpeakerMixData(data);
    if (!m_currentPresetId.isEmpty()) {
        if (const auto preset = SpeakerMixPresetStore::findPreset(m_currentPresetId)) {
            data.sourcePresetId = preset->id;
            data.sourcePresetName = preset->name;
            data.sourcePresetDirty =
                !SpeakerMixPresetStore::speakerMixDataMatchesPreset(*preset, m_singerInfo, data);
            data = normalizeSpeakerMixData(data);
        }
    }
    return data;
}

void SpeakerMixDialog::selectPreset(int index) {
    if (index < 0 || index >= m_presetIds.size())
        return;
    if (index == 0) {
        initializePreset();
        return;
    }
    if (applyPresetToUi(m_presetIds[index]))
        m_currentPresetId = m_presetIds[index];
    emit presetsChanged();
}

void SpeakerMixDialog::updatePromptCommands(bool enabled) {
    setOkEnabled(enabled);
    setCancelEnabled(enabled);
}

void SpeakerMixDialog::openPresetPrompt(const QString &message, bool naming,
                                        std::function<void(const QString &)> confirmed) {
    if (m_prompt)
        return;
    const auto promptKind = naming ? PresetPrompt::Kind::Name : PresetPrompt::Kind::Confirmation;
    const auto initialText = naming && presetIndex() > 0 ? m_presetNames.at(presetIndex()) : QString{};
    updatePromptCommands(false);
    m_prompt = PresetPrompt::open(*this, *formItem(), promptKind, message, initialText,
        [this, naming, confirmed = std::move(confirmed)](const std::optional<QString> &answer) {
            m_prompt.clear();
            updatePromptCommands(true);
            if (answer)
                confirmed(*answer);
            requestActivate();
            QMetaObject::invokeMethod(formItem(), "restorePromptFocus", Q_ARG(bool, naming));
        }, QStringLiteral("mix"));
}

void SpeakerMixDialog::promptSavePreset() {
    openPresetPrompt(tr("Preset name"), true, [this](const QString &name) { savePreset(name); });
}

void SpeakerMixDialog::promptInitializePreset() {
    openPresetPrompt(tr("Reset to init preset?\nAll current mix settings will be lost."), false,
                     [this](const QString &) { initializePreset(); });
}

void SpeakerMixDialog::promptDeletePreset() {
    openPresetPrompt(tr("Delete this preset?"), false, [this](const QString &) { deletePreset(); });
}

void SpeakerMixDialog::savePreset(const QString &input) {
    const auto name = input.trimmed();
    if (name.isEmpty())
        return;
    const auto data = buildCurrentSpeakerMixData();
    if (isSpeakerMixDataSingle(data))
        return;

    SpeakerMixPreset preset;
    preset.name = name;
    preset.packageId = m_singerInfo.packageId();
    preset.singerId = m_singerInfo.singerId();
    preset.packageVersion = m_singerInfo.packageVersion();
    preset.sources = data.sources;
    preset.fixedWeights = data.fixedWeights;

    if (const auto existing = SpeakerMixPresetStore::findPresetByName(m_singerInfo, name))
        preset.id = existing->id;

    if (const auto saved = SpeakerMixPresetStore::savePreset(preset)) {
        reloadPresets(saved->id);
    } else {
        Toast::show(tr("Failed to save preset"));
    }
}

void SpeakerMixDialog::deletePreset() {
    if (m_currentPresetId.isEmpty())
        return;
    SpeakerMixPresetStore::deletePreset(m_currentPresetId);
    reloadPresets();
    m_mixList->setSpeakers(m_speakerIds);
}

void SpeakerMixDialog::initializePreset() {
    m_currentPresetId.clear();
    emit presetsChanged();
    m_mixList->setSpeakers(m_speakerIds);
}

void SpeakerMixDialog::toggleSource(const QString &id) {
    if (m_mixList->getLabels().contains(id))
        m_mixList->removeSpeaker(id);
    else
        m_mixList->addSpeaker(id);
}

void SpeakerMixDialog::selectAllSources() {
    auto ids = m_speakerIds;
    ids.sort();
    for (const auto &id : ids)
        m_mixList->addSpeaker(id);
}

void SpeakerMixDialog::invertSources() {
    auto ids = m_speakerIds;
    ids.sort();
    auto selected = ids;
    for (const auto &id : m_mixList->getLabels())
        selected.removeAll(id);
    if (selected.isEmpty() && !ids.isEmpty())
        selected.append(ids.first());
    m_mixList->setSpeakers(selected);
}

QVector<double> SpeakerMixDialog::currentFullWeights() const {
    QVector<double> result;
    const auto values = m_mixList->getMixBar()->getDoubleValues();
    result.reserve(values.size());
    for (const double value : values)
        result.append(value / 100.0);
    return result;
}

SpeakerInfo SpeakerMixDialog::speakerById(const QString &id) const {
    for (const auto &speaker : m_singerInfo.speakers()) {
        if (speaker.id() == id)
            return speaker;
    }
    return {};
}
