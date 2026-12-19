#pragma once

#include <QObject>
#include <QString>
#include <atomic>
#include <thread>

#include "pulse_capture.h"

struct StreamParams {
    QString host;          // "127.0.0.1" for ADB, phone IP for WiFi Direct
    quint16 port = 8080;
    QString source;        // empty => @DEFAULT_MONITOR@
    LatencyProfile profile = LatencyProfile::LowLatency;
    bool suppressSilence = true;
};

// Owns the blocking PulseAudio capture + raw TCP sender on a dedicated thread
// so the Qt UI event loop stays completely idle (zero timers, zero wakeups).
class Streamer : public QObject {
    Q_OBJECT
public:
    explicit Streamer(QObject* parent = nullptr);
    ~Streamer() override;

    bool isRunning() const { return m_running.load(); }
    void start(const StreamParams& params);
    void stop();

signals:
    void statusChanged(const QString& text);
    void runningChanged(bool running);

private:
    void runLoop(StreamParams params);
    int connectTcp(const QString& host, quint16 port);

    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_running{false};
    std::atomic<int>  m_sock{-1};
    std::thread       m_thread;
};
