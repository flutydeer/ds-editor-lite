#pragma once

#include <memory>
#include <optional>

#include <QObject>
#include <TalcsMidi/MidiMessageListener.h>

#include <Modules/Audio/utils/MidiPortList.h>

namespace talcs {
    class MidiMessageIntegrator;
}

/// All driver calls, including destruction of the active port, run on the MIDI thread.
class MidiInputBackend {
public:
    virtual ~MidiInputBackend() = default;
    virtual std::optional<QStringList> enumerate() = 0;
    /// A failed switch must leave the previous input attached.
    virtual bool open(int index, const QString &name, talcs::MidiMessageListener *errors,
                      QString &error) = 0;
    virtual bool isReady() const = 0;
    virtual void close() = 0;
};

struct MidiInputState {
    MidiPortList ports;
    QString deviceId;
    QString error;
    bool ready = false;
};

class MidiInputWorker final : public QObject {
    Q_OBJECT
public:
    MidiInputWorker(std::unique_ptr<MidiInputBackend> backend,
                    const std::shared_ptr<talcs::MidiMessageIntegrator> &integrator,
                    const QString &deviceId);
    ~MidiInputWorker() override;

    void refresh(const QString &requestedId);
    void shutdown();

signals:
    void refreshed(const MidiInputState &state);
    void deviceLost(const QString &error);

private:
    class ErrorListener;
    bool tryOpen(const QString &id);
    void close();

    MidiInputState m_state;
    std::unique_ptr<ErrorListener> m_errors;
    std::unique_ptr<MidiInputBackend> m_backend;
};
