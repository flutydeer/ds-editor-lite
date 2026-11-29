#ifndef HEADLESSOPENREQUESTQUEUE_H
#define HEADLESSOPENREQUESTQUEUE_H

#include "Automation/Public/PublicAutomationRegistry.h"
#include "SingleInstanceProtocol.h"

#include <QObject>
#include <QQueue>

#include <functional>

namespace Automation {
    class CoreRuntime;
}

class HeadlessOpenRequestQueue final : public QObject {
public:
    HeadlessOpenRequestQueue(Automation::CoreRuntime &runtime,
                             const Automation::PublicAutomationHostServices &services);

    // Admission is independent of GUI readiness: a healthy Headless primary
    // has no window, and that is not a failure. localStartup bypasses the
    // external in-flight cap for this process's own command-line paths.
    AdmissionResult take(const SingleInstanceRequest &request, bool localStartup = false);
    void waitUntilIdle();

private:
    void dispatchNext();
    void taskFinished(const Automation::AutomationTaskSnapshot &snapshot);
    void completeIdleWait();

    Automation::CoreRuntime &m_runtime;
    const Automation::PublicAutomationHostServices &m_services;
    struct OpenPath {
        QString path;
        bool initialDocument;
    };
    QQueue<OpenPath> m_paths;
    bool m_busy = false;
    std::function<void()> m_idleCallback;
};

#endif // HEADLESSOPENREQUESTQUEUE_H
