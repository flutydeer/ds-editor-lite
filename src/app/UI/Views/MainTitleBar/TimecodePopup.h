#pragma once

#include "Model/AppOptions/Options/AppearanceOption.h"
#include "UI/Views/Common/TransportPopupWindow.h"
#include <QStringListModel>

class AppModel;

class TimecodePopup final : public TransportPopupWindow {
    Q_OBJECT
    Q_PROPERTY(QString musicalPosition READ musicalPosition NOTIFY positionChanged)
    Q_PROPERTY(QString elapsedPosition READ elapsedPosition NOTIFY positionChanged)
    Q_PROPERTY(int formatIndex READ formatIndex NOTIFY formatIndexChanged)
public:
    explicit TimecodePopup(QObject *owner = nullptr);
    void setPosition(int tick);
    void setFormat(AppearanceOption::TimecodeFormat format);
    void showAt(const QPoint &globalPos);
    QString musicalPosition() const;
    QString elapsedPosition() const;

    int formatIndex() const {
        return static_cast<int>(m_format);
    }

    Q_INVOKABLE void submitPosition(const QString &text, bool elapsed);
    Q_INVOKABLE void selectFormat(int index);
signals:
    void positionSubmitted(int tick);
    void formatChanged(AppearanceOption::TimecodeFormat format);
    void positionChanged();
    void formatIndexChanged();

protected:
    bool ensureForm() override;

private:
    void retranslate();
    AppModel *const m_model;
    QStringListModel m_formats;
    int m_tick = 0;
    AppearanceOption::TimecodeFormat m_format = AppearanceOption::TimecodeFormat::BarBeatTick;
};
