#include "TimePopupWidget.h"

#include "UI/Utils/TimecodeFormatUtils.h"
#include "Utils/FontManager.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/Support/SystemUtils.h>

using Format = AppearanceOption::TimecodeFormat;

TimePopupWidget::TimePopupWidget(QObject *owner) : TransportPopupWindow(owner), m_model(appModel) {
    setObjectName(QStringLiteral("timePopup"));
    retranslate();
    connect(this, &TransportPopupWindow::languageChanged, this, &TimePopupWidget::retranslate);
    connect(m_model, &AppModel::timelineChanged, this, &TimePopupWidget::positionChanged);
    connect(m_model, &AppModel::modelChanged, this, &TimePopupWidget::positionChanged);
}

void TimePopupWidget::retranslate() {
    m_formats.setStringList({tr("Bar:Beat:Tick"), tr("Min:Sec.Ms"), tr("Both")});
    emit positionChanged();
}

void TimePopupWidget::setPosition(int tick) {
    if (m_tick == tick)
        return;
    m_tick = tick;
    if (isVisible())
        emit positionChanged();
}

QString TimePopupWidget::musicalPosition() const {
    return TimecodeFormatUtils::formatPosition(m_model->timeline(), m_tick, Format::BarBeatTick);
}

QString TimePopupWidget::elapsedPosition() const {
    return TimecodeFormatUtils::formatPosition(m_model->timeline(), m_tick, Format::Time);
}

void TimePopupWidget::submitPosition(const QString &text, bool elapsed) {
    const auto format = elapsed ? Format::Time : Format::BarBeatTick;
    int tick = m_tick;
    if (TimecodeFormatUtils::parsePosition(m_model->timeline(), text, format, &tick) &&
        tick != m_tick) {
        m_tick = tick;
        emit positionSubmitted(tick);
    }
    emit positionChanged();
}

void TimePopupWidget::setFormat(Format format) {
    if (m_format == format)
        return;
    m_format = format;
    emit formatIndexChanged();
}

void TimePopupWidget::selectFormat(int index) {
    if (index < 0 || index >= m_formats.rowCount() || index == formatIndex())
        return;
    setFormat(static_cast<Format>(index));
    emit formatChanged(m_format);
}

void TimePopupWidget::showAt(const QPoint &globalPos) {
    emit positionChanged();
    showFormAt(globalPos, QUrl(QStringLiteral("qrc:/ui/TransportTimecode.qml")),
               {
                   {"controller",   QVariant::fromValue(this)              },
                   {"formats",      QVariant::fromValue(&m_formats)        },
                   {"musicFont",    FontManager::instance().musicUIFont(13)},
                   {"nativeBorder", SystemUtils::isWindows11()             }
    });
}
