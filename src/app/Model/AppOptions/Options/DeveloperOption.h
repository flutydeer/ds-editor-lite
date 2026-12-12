#ifndef DEVELOPEROPTION_H
#define DEVELOPEROPTION_H

#include "Global/AppOptionsGlobal.h"
#include "Model/AppOptions/IOption.h"

class DeveloperOption final : public IOption {
public:
    DeveloperOption() : IOption("developer") {}

    void load(const QJsonObject &object) override;
    void save(QJsonObject &object) override;

    AppOptionsGlobal::DeveloperSettings settings;
};

#endif // DEVELOPEROPTION_H
