#pragma once

class QQmlEngine;

// Shared by C++ editor controls that do not have an enclosing QML component.
QQmlEngine &sharedEditorQmlEngine();
