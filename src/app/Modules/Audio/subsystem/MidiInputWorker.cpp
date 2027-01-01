#include "MidiInputWorker.h"

#include "MidiSystem.h"

#include <TalcsMidi/MidiInputDevice.h>
#include <TalcsMidi/MidiMessageIntegrator.h>

#include <QPointer>
#include <QThread>

#include <exception>

#ifdef Q_OS_WIN
#  include <Windows.h>
#  include <mmsystem.h>
#endif

namespace {
    class TalcsMidiInput final : public MidiInputBackend {
    public:
        explicit TalcsMidiInput(const std::shared_ptr<talcs::MidiMessageIntegrator> &integrator)
            : m_integrator(integrator) {
        }

        std::optional<QStringList> enumerate() override {
#ifdef Q_OS_WIN
            // Avoid RtMidi's repeated stderr warning when there are no inputs.
            if (midiInGetNumDevs() == 0)
                return QStringList{};
            if (QThread::currentThread()->isInterruptionRequested())
                return std::nullopt;
#endif
            return talcs::MidiInputDevice::devices();
        }

        bool open(int index, const QString &name, talcs::MidiMessageListener *errors,
                  QString &error) override {
            auto candidate = std::make_unique<talcs::MidiInputDevice>(index);
            if (QThread::currentThread()->isInterruptionRequested())
                return false;
            if (!candidate->open()) {
                error = candidate->errorString();
                return false;
            }
            // Indices can shift between enumeration and opening.
            if (candidate->name() != name || QThread::currentThread()->isInterruptionRequested())
                return false;
            auto integrator = m_integrator.lock();
            if (!integrator)
                return false;
            m_device = std::move(candidate);
            m_attached = std::move(integrator);
            m_device->listener()->addFilter(m_attached.get());
            m_device->listener()->addFilter(errors);
            return true;
        }

        bool isReady() const override {
            return m_device && m_device->isOpen() && m_device->errorString().isEmpty();
        }

        void close() override {
            m_device.reset();
            m_attached.reset();
        }

    private:
        // Only an attached device needs to keep its listener alive during shutdown.
        std::weak_ptr<talcs::MidiMessageIntegrator> m_integrator;
        std::shared_ptr<talcs::MidiMessageIntegrator> m_attached;
        std::unique_ptr<talcs::MidiInputDevice> m_device;
    };
}

class MidiInputWorker::ErrorListener final : public QObject, public talcs::MidiMessageListener {
public:
    explicit ErrorListener(MidiInputWorker *worker) : m_worker(worker) {
    }

private:
    void processError(const QString &error) override {
        // Only the current connection keeps its listener alive. An old port's
        // queued error must not close its replacement.
        QMetaObject::invokeMethod(
            m_worker,
            [worker = m_worker, source = QPointer(this), error] {
                if (!source)
                    return;
                worker->m_state.error = error;
                worker->close();
                emit worker->deviceLost(error);
            },
            Qt::QueuedConnection);
    }

    MidiInputWorker *const m_worker;
};

MidiInputWorker::MidiInputWorker(std::unique_ptr<MidiInputBackend> backend,
                                 const std::shared_ptr<talcs::MidiMessageIntegrator> &integrator,
                                 const QString &deviceId)
    : m_backend(std::move(backend)) {
    if (!m_backend)
        m_backend = std::make_unique<TalcsMidiInput>(integrator);
    m_state.deviceId = deviceId;
}

MidiInputWorker::~MidiInputWorker() = default;

void MidiInputWorker::shutdown() {
    // Closing a driver can itself block. Do it before emitting QThread::finished.
    close();
    QThread::currentThread()->quit();
}

void MidiInputWorker::refresh(const QString &requestedId) {
    if (QThread::currentThread()->isInterruptionRequested())
        return;
    std::optional<QStringList> names;
    try {
        names = m_backend->enumerate();
    } catch (const std::exception &error) {
        qWarning() << "Audio::MidiSystem: cannot enumerate MIDI inputs:" << error.what();
    }
    if (QThread::currentThread()->isInterruptionRequested())
        return;
    if (!names) {
        // A failed poll neither disconnects an input nor authorizes opening a stale index.
        if (!requestedId.isEmpty())
            m_state.error = MidiSystem::tr("The MIDI input device is unavailable.");
        emit refreshed(m_state);
        return;
    }

    const auto previous = m_state.ports;
    m_state.ports = MidiPortList(*names);
    if (m_state.ready && !m_backend->isReady())
        close();
    const auto action = m_state.ports.deviceAction(m_state.deviceId, m_state.ready, previous);
    if (action == MidiPortList::DeviceAction::Close)
        close();

    if (!requestedId.isEmpty()) {
        tryOpen(requestedId);
    } else if (m_state.deviceId.isEmpty()) {
        // A fresh profile follows the first port that can actually be opened.
        for (const auto &id : m_state.ports.ids()) {
            if (tryOpen(id))
                break;
        }
    } else if (action == MidiPortList::DeviceAction::Open) {
        tryOpen(m_state.deviceId);
    }
    emit refreshed(m_state);
}

bool MidiInputWorker::tryOpen(const QString &id) {
    if (QThread::currentThread()->isInterruptionRequested())
        return false;
    m_state.error.clear();
    if (m_state.ready && id == m_state.deviceId)
        return true;
    const auto index = m_state.ports.ids().indexOf(id);
    if (index >= 0) {
        try {
            auto errors = std::make_unique<ErrorListener>(this);
            if (m_backend->open(int(index), MidiPortList::nameOf(id), errors.get(),
                                m_state.error)) {
                m_errors = std::move(errors);
                m_state.deviceId = id;
                m_state.ready = true;
                return true;
            }
        } catch (const std::exception &error) {
            m_state.error = QString::fromUtf8(error.what());
        }
    }
    if (m_state.error.isEmpty())
        m_state.error = MidiSystem::tr("The MIDI input device is unavailable.");
    return false;
}

void MidiInputWorker::close() {
    m_backend->close();
    m_errors.reset();
    m_state.ready = false;
}
