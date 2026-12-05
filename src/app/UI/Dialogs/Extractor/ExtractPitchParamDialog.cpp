#include "ExtractPitchParamDialog.h"

#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <QGuiApplication>
#include <QQuickItem>

ExtractPitchParamDialog::ExtractPitchParamDialog(const QList<AudioClip *> &clips, WindowDialogs::Owner parent)
    : OKCancelDialog(parent) {
    setTitle(tr("Extract Pitch Parameter"));
    setHeading(tr("Select an audio clip"));
    setMinimumWidth(480);

    QStringList labels;
    for (const auto *clip : clips) {
        labels.append(QStringLiteral("%1 (%2)").arg(clip->name(), clip->path()));
        m_clipIds.append(clip->id());
    }
    setOkEnabled(false);
    setFormSource(QUrl(QStringLiteral("qrc:/ui/PitchSourceList.qml")),
                  {{"controller", QVariant::fromValue(this)}, {"labels", labels},
                   {"controlFont", QGuiApplication::font()}});
    fitToForm();
    setMinimumHeight(chromeHeight() + formItem()->property("rowHeight").toInt());
    connect(this, &QuickFormDialog::rejected, this, [this] {
        formItem()->setProperty("currentIndex", -1);
        selectSource(-1);
    });
}

ExtractPitchParamDialog::~ExtractPitchParamDialog() {
    setFormSource({});
}

void ExtractPitchParamDialog::selectSource(int row) {
    selectedClipId = m_clipIds.value(row, -1);
    setOkEnabled(selectedClipId != -1);
}
