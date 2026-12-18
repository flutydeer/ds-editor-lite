#include "TimecodePopup.h"

#include "UI/Utils/TimecodeFormatUtils.h"
#include "Utils/FontManager.h"
#include <lite/ProjectModel/AppModel/AppModel.h>

using Format = AppearanceOption::TimecodeFormat;

TimecodePopup::TimecodePopup(QObject *owner) : TransportPopupWindow(owner), m_model(appModel) {
    setObjectName(QStringLiteral("timePopup"));
    retranslate();
    connect(this, &TransportPopupWindow::languageChanged, this, &TimecodePopup::retranslate);
    connect(m_model, &AppModel::timelineChanged, this, &TimecodePopup::positionChanged);
    connect(m_model, &AppModel::modelChanged, this, &TimecodePopup::positionChanged);
}

void TimecodePopup::retranslate() {
    m_formats.setStringList({tr("Bar:Beat:Tick"), tr("Min:Sec.Ms"), tr("Both")});
    emit positionChanged();
}

void TimecodePopup::setPosition(int tick) {
    if (m_tick == tick)
        return;
    m_tick = tick;
    if (isVisible())
        emit positionChanged();
}

QString TimecodePopup::musicalPosition() const {
    return TimecodeFormatUtils::formatPosition(m_model->timeline(), m_tick, Format::BarBeatTick);
}

QString TimecodePopup::elapsedPosition() const {
    return TimecodeFormatUtils::formatPosition(m_model->timeline(), m_tick, Format::Time);
}

void TimecodePopup::submitPosition(const QString &text, bool elapsed) {
    const auto format = elapsed ? Format::Time : Format::BarBeatTick;
    int tick = m_tick;
    if (TimecodeFormatUtils::parsePosition(m_model->timeline(), text, format, &tick) &&
        tick != m_tick) {
        m_tick = tick;
        emit positionSubmitted(tick);
    }
    emit positionChanged();
}

void TimecodePopup::setFormat(Format format) {
    if (m_format == format)
        return;
    m_format = format;
    emit formatIndexChanged();
}

void TimecodePopup::selectFormat(int index) {
    if (index < 0 || index >= m_formats.rowCount() || index == formatIndex())
        return;
    setFormat(static_cast<Format>(index));
    emit formatChanged(m_format);
}

bool TimecodePopup::ensureForm() {
    return ensureFormLoaded(QUrl(QStringLiteral("qrc:/ui/TransportTimecode.qml")),
                            {
                                {"controller", QVariant::fromValue(this)              },
                                {"formats",    QVariant::fromValue(&m_formats)        },
                                {"musicFont",  FontManager::instance().musicUIFont(13)}
    });
}

void TimecodePopup::showAt(const QPoint &globalPos) {
    emit positionChanged();
    if (ensureForm())
        showFormAt(globalPos);
}
