#ifndef RESTARTER_H
#define RESTARTER_H

#include <QString>

// The application consumes the restart request after leaving its event loop.
class Restarter {
public:
    explicit Restarter(const QString &workingDir);

    static void requestRestart();
    static bool restartRequested();
    int restartOrExit(int exitCode) const;
    int restart(int exitCode) const;

private:
    QString m_workingDir;
};

#endif // RESTARTER_H
