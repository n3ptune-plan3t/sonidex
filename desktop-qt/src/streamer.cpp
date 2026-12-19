#include "streamer.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <vector>

namespace {

bool sendAll(int fd, const uint8_t* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

} // namespace

Streamer::Streamer(QObject* parent) : QObject(parent) {}

Streamer::~Streamer() {
    stop();
}

void Streamer::start(const StreamParams& params) {
    if (m_running.load()) {
        return;
    }
    stop();
    m_stop.store(false);
    m_running.store(true);
    emit runningChanged(true);
    emit statusChanged(QStringLiteral("Streaming active..."));
    m_thread = std::thread(&Streamer::runLoop, this, params);
}

void Streamer::stop() {
    m_stop.store(true);
    int fd = m_sock.exchange(-1);
    if (fd >= 0) {
        ::shutdown(fd, SHUT_RDWR);
        ::close(fd);
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    if (m_running.exchange(false)) {
        emit runningChanged(false);
    }
}

int Streamer::connectTcp(const QString& host, quint16 port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    const std::string h = host.toStdString();
    const std::string p = std::to_string(port);
    addrinfo* res = nullptr;
    if (::getaddrinfo(h.c_str(), p.c_str(), &hints, &res) != 0 || !res) {
        return -1;
    }

    int fd = -1;
    for (addrinfo* ai = res; ai; ai = ai->ai_next) {
        if (m_stop.load()) {
            break;
        }
        int s = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s < 0) {
            continue;
        }
        if (::connect(s, ai->ai_addr, ai->ai_addrlen) == 0) {
            int one = 1;
            ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
            fd = s;
            break;
        }
        ::close(s);
    }
    ::freeaddrinfo(res);
    return fd;
}

void Streamer::runLoop(StreamParams params) {
    constexpr int kMaxRetries = 5;
    int backoffMs = 500;

    const size_t chunkBytes = profileFrames(params.profile) * PulseCapture::kFrameBytes;
    const uint64_t hangoverFrames = (PulseCapture::kSampleRate * 750) / 1000; // 750 ms
    std::vector<uint8_t> buf(chunkBytes); // single reusable capture buffer

    for (int attempt = 1; attempt <= kMaxRetries && !m_stop.load(); ++attempt) {
        int fd = connectTcp(params.host, params.port);
        if (fd < 0) {
            if (m_stop.load()) {
                break;
            }
            if (attempt == kMaxRetries) {
                emit statusChanged(QStringLiteral("Connection failed."));
                break;
            }
            emit statusChanged(QStringLiteral("Disconnected. Reconnecting (%1/%2)...")
                                   .arg(attempt).arg(kMaxRetries));
            for (int slept = 0; slept < backoffMs && !m_stop.load(); slept += 50) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            backoffMs = std::min(backoffMs * 2, 4000);
            continue;
        }
        m_sock.store(fd);

        PulseCapture cap;
        std::string capErr;
        if (!cap.open(params.source.toStdString(), params.profile, capErr)) {
            int cur = m_sock.exchange(-1);
            if (cur >= 0) {
                ::close(cur);
            }
            emit statusChanged(QString::fromStdString(capErr));
            break;
        }

        emit statusChanged(QStringLiteral("Streaming active..."));
        backoffMs = 500;
        attempt = 0; // reset retry counter once a stream establishes

        uint64_t quietFrames = 0;
        const uint64_t chunkFrames = profileFrames(params.profile);
        while (!m_stop.load()) {
            if (!cap.read(buf.data(), buf.size())) {
                break;
            }
            if (params.suppressSilence) {
                if (PulseCapture::isSilent(buf.data(), buf.size())) {
                    quietFrames += chunkFrames;
                    if (quietFrames > hangoverFrames) {
                        continue; // nothing audible: send nothing, let radio/USB idle
                    }
                } else {
                    quietFrames = 0;
                }
            }
            if (!sendAll(fd, buf.data(), buf.size())) {
                break;
            }
        }

        cap.close();
        int cur = m_sock.exchange(-1);
        if (cur >= 0) {
            ::close(cur);
        }
    }

    if (m_running.exchange(false)) {
        emit runningChanged(false);
    }
}
