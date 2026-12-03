#include "SpeakerMixDialog.h"
#include "SpeakerMixBar.h"
#include "SpeakerMixList.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QQuickWidget>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QDialogButtonBox>
#include <QStyle>
#include <QStyleOption>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>
#include <utility>

using namespace SpeakerMixModel;

namespace {
    class SpeakerPromptIcons final : public QQuickImageProvider {
    public:
        explicit SpeakerPromptIcons(QWidget *owner)
            : QQuickImageProvider(QQuickImageProvider::Pixmap), m_owner(owner) {
        }

        QPixmap requestPixmap(const QString &id, QSize *size, const QSize &) override {
            const int side =
                m_owner->style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, m_owner);
            const auto icon =
                m_owner->style()->standardIcon(QStyle::SP_MessageBoxQuestion, nullptr, m_owner);
            const qreal ratio = id.section('/', -1).toDouble();
            auto pixels = icon.pixmap(QSize(side, side), ratio > 0 ? ratio : 1);
            if (size)
                *size = pixels.size();
            pixels.setDevicePixelRatio(1);
            return pixels;
        }

    private:
        QWidget *m_owner;
    };
}

SpeakerMixDialog::SpeakerMixDialog(const SingerInfo &singerInfo, const SpeakerMixData &mixData,
                                   QWidget *parent)
    : OKCancelDialog(parent), m_singerInfo(singerInfo) {
    QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
    setWindowTitle(tr("Speaker Mix"));
    setTitle(tr("Speaker Mix"));
    setMinimumSize(480, 312);

    for (const auto &speaker : singerInfo.speakers())
        m_speakerIds.append(speaker.id());
    auto *bar = new SpeakerMixBar;
    m_mixList = new SpeakerMixList(singerInfo.speakers(), *bar, this);
    applySpeakerMixDataToUi(mixData);
    reloadPresets(mixData.sourcePresetId);

    m_view = new QQuickWidget(body());
    bar->setParent(m_view);
    m_view->setObjectName(QStringLiteral("speakerMixForm"));
    m_view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_view->setFocusPolicy(Qt::StrongFocus);
    m_view->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    installEditorQuickIcons(*m_view->engine());
    m_view->engine()->addImageProvider(QStringLiteral("speaker-prompt"),
                                       new SpeakerPromptIcons(this));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &SpeakerMixDialog::appearanceChanged);
    const auto refreshSurface = [this] {
        m_view->setClearColor(
            ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
    };
    refreshSurface();
    connect(this, &SpeakerMixDialog::appearanceChanged, m_view, refreshSurface);
    m_view->setInitialProperties({
        {"editor",      QVariant::fromValue(this)     },
        {"sources",     QVariant::fromValue(m_mixList)},
        {"controlFont", font()                        }
    });
    m_view->setSource(QUrl(QStringLiteral("qrc:/ui/SpeakerMixForm.qml")));
    if (auto *root = m_view->rootObject()) {
        connect(root, SIGNAL(promptVisibleChanged(bool)), this, SLOT(onPromptVisibleChanged(bool)));
        observeQuickWidgetOrigin(
            *m_view, *root, [root](QPointF origin) { root->setProperty("rootOrigin", origin); });
        if (auto *slot = root->findChild<QQuickItem *>(QStringLiteral("speakerMixBarSlot"))) {
            bar->setParentItem(slot);
            const auto resizeBar = [bar, slot] { bar->setSize(slot->size()); };
            connect(slot, &QQuickItem::widthChanged, bar, resizeBar);
            connect(slot, &QQuickItem::heightChanged, bar, resizeBar);
            resizeBar();
        }
    }
    auto *layout = new QVBoxLayout(body());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_view);
    connect(okButton(), &AccentButton::clicked, this, [this] {
        m_result = buildCurrentSpeakerMixData();
        accept();
    });
    connect(cancelButton(), &Button::clicked, this, &Dialog::reject);
}

SpeakerMixDialog::~SpeakerMixDialog() {
    delete std::exchange(m_view, nullptr);
}

void SpeakerMixDialog::onPromptVisibleChanged(bool visible) {
    okButton()->setDisabled(visible);
    cancelButton()->setDisabled(visible);
    if (visible)
        return;
    QTimer::singleShot(0, this, [this] {
        if (!m_view || !isVisible() || !okButton()->isEnabled())
            return;
        activateWindow();
        m_view->setFocus(Qt::PopupFocusReason);
        if (auto *form = m_view->rootObject())
            QMetaObject::invokeMethod(form, "restorePromptFocus");
    });
}

void SpeakerMixDialog::reject() {
    bool dismissed = false;
    if (m_view && m_view->rootObject())
        QMetaObject::invokeMethod(m_view->rootObject(), "dismissPrompt",
                                  Q_RETURN_ARG(bool, dismissed));
    if (!dismissed)
        OKCancelDialog::reject();
}

QVariantMap SpeakerMixDialog::mixColors() const {
    QVariantMap colors;
    const auto *theme = ThemeManager::instance();
    for (const auto token : {"surface.window",
                             "surface.panel",
                             "surface.popup",
                             "surface.input",
                             "text.primary",
                             "text.accent",
                             "text.secondary",
                             "selection.fill",
                             "selection.inactiveFill",
                             "icon.primary",
                             "border.strong",
                             "selection.text",
                             "selection.textFill",
                             "control.fill.default",
                             "control.fill.pressed",
                             "control.fill.hover",
                             "control.fill.disabled",
                             "control.border.default",
                             "control.border.focus",
                             "control.border.checked",
                             "control.foreground.default",
                             "control.foreground.pressed",
                             "control.foreground.disabled",
                             "accent.default",
                             "accent.hover",
                             "accent.subtle",
                             "speakerMix.position.fill",
                             "speakerMix.position.text",
                             "speakerMix.position.border",
                             "speakerMix.dividerDragging"})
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

QWindow *SpeakerMixDialog::promptOwner() const {
    auto *owner = windowHandle();
    if (owner)
        QQmlEngine::setObjectOwnership(owner, QQmlEngine::CppOwnership);
    return owner;
}

QVariantMap SpeakerMixDialog::promptLayout() const {
    QStyleOption option;
    option.initFrom(this);
    const auto metric = [&](QStyle::PixelMetric key) {
        return style()->pixelMetric(key, &option, this);
    };
    const auto order = style()->styleHint(QStyle::SH_DialogButtonLayout, &option, this);
    return {
        {"margin", metric(QStyle::PM_LayoutLeftMargin)},
        {"spacing", qMax(0, metric(QStyle::PM_LayoutVerticalSpacing))},
        {"iconSide", metric(QStyle::PM_MessageBoxIconSize)},
        {"reverseButtons",
         order == QDialogButtonBox::MacLayout || order == QDialogButtonBox::GnomeLayout}
    };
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
