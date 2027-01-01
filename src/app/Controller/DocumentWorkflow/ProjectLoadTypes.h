#ifndef PROJECTLOADTYPES_H
#define PROJECTLOADTYPES_H

#include <lite/ProjectModel/AppModel/LoopSettings.h>
#include <lite/ProjectModel/AppModel/ProjectModelData.h>
#include <lite/Support/FileTarget.h>

#include <QString>

#include <variant>

enum class ProjectLoadPurpose { Open, Import };
enum class ProjectSourceKind { Native, Foreign };

struct ProjectLoadProgress {
    QString title;
    QString message;
    int minimum = 0;
    int maximum = 100;
    int value = 0;
    bool indeterminate = false;
};

struct ProjectOperationError {
    QString title;
    QString message;
};

struct ReplaceProjectPayload {
    ProjectModelData model;
    LoopSettings loopSettings;
    ProjectSourceKind sourceKind = ProjectSourceKind::Native;
    QString sourcePath;
    QString displayName;
    FileSystem::FileVersion sourceVersion;
};

struct AppendProjectPayload {
    ProjectModelData model;
    bool importTempo = false;
    bool importTimeSignature = false;
    QString sourcePath;
};

using PreparedProject = std::variant<std::monostate, ReplaceProjectPayload, AppendProjectPayload>;

#endif // PROJECTLOADTYPES_H
