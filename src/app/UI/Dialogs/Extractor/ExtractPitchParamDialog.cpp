#include "ExtractPitchParamDialog.h"

#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/GUI/Controls/AccentButton.h>
#include <QQuickWidget>
#include <QVBoxLayout>

ExtractPitchParamDialog::ExtractPitchParamDialog(const QList<AudioClip *> &clips, QWidget *parent)
    : OKCancelDialog(parent) {
    setWindowTitle(tr("Extract Pitch Parameter"));
    setTitle(tr("Select an audio clip"));
    setMinimumWidth(480);

    QStringList labels;
    for (const auto *clip : clips) {
        labels.append(QStringLiteral("%1 (%2)").arg(clip->name(), clip->path()));
        m_clipIds.append(clip->id());
    }
    auto *view = new QQuickWidget(body());
    view->setObjectName(QStringLiteral("pitchSources"));
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setFocusPolicy(Qt::StrongFocus);
    view->setClearColor(Qt::transparent);
    view->setInitialProperties({{"controller", QVariant::fromValue(this)},
                                {"labels", labels}, {"controlFont", font()}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/PitchSourceList.qml")));
    auto *layout = new QVBoxLayout(body());
    layout->setContentsMargins({});
    layout->addWidget(view);
    okButton()->setEnabled(false);
    connect(okButton(), &Button::clicked, this, &Dialog::accept);
    connect(cancelButton(), &Button::clicked, this, &Dialog::reject);
    connect(this, &Dialog::rejected, this, [this] { selectedClipId = -1; });
}

void ExtractPitchParamDialog::selectSource(int row) {
    selectedClipId = m_clipIds.value(row, -1);
    okButton()->setEnabled(selectedClipId != -1);
}
