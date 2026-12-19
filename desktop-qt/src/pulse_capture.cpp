#include "pulse_capture.h"

#include <dlfcn.h>
#include <cstring>

namespace {

constexpr int kPaStreamRecord = 2;
constexpr int kPaSampleS16LE  = 3;
constexpr int16_t kSilenceThreshold = 4; // ~ -78 dBFS

struct PaSampleSpec {
    int format;
    uint32_t rate;
    uint8_t channels;
};

struct PaBufferAttr {
    uint32_t maxlength;
    uint32_t tlength;
    uint32_t prebuf;
    uint32_t minreq;
    uint32_t fragsize;
};

} // namespace

PulseCapture::~PulseCapture() {
    close();
    if (m_lib) {
        dlclose(m_lib);
        m_lib = nullptr;
    }
}

bool PulseCapture::loadLibrary(std::string& errOut) {
    if (m_lib && m_paNew && m_paRead && m_paFree) {
        return true;
    }
    m_lib = dlopen("libpulse-simple.so.0", RTLD_LAZY | RTLD_LOCAL);
    if (!m_lib) {
        errOut = "libpulse-simple.so.0 not found (install PulseAudio or PipeWire Pulse shim).";
        return false;
    }
    m_paNew      = reinterpret_cast<decltype(m_paNew)>(dlsym(m_lib, "pa_simple_new"));
    m_paRead     = reinterpret_cast<decltype(m_paRead)>(dlsym(m_lib, "pa_simple_read"));
    m_paFree     = reinterpret_cast<decltype(m_paFree)>(dlsym(m_lib, "pa_simple_free"));
    m_paStrerror = reinterpret_cast<decltype(m_paStrerror)>(dlsym(m_lib, "pa_strerror"));
    if (!m_paNew || !m_paRead || !m_paFree) {
        dlclose(m_lib);
        m_lib = nullptr;
        errOut = "Missing symbols in libpulse-simple.so.0.";
        return false;
    }
    return true;
}

bool PulseCapture::open(const std::string& device, LatencyProfile profile, std::string& errOut) {
    close();
    if (!loadLibrary(errOut)) {
        return false;
    }

    PaSampleSpec spec{};
    spec.format = kPaSampleS16LE;
    spec.rate = kSampleRate;
    spec.channels = kChannels;

    const uint32_t fragBytes = profileFrames(profile) * static_cast<uint32_t>(kFrameBytes);
    PaBufferAttr attr{};
    attr.maxlength = static_cast<uint32_t>(-1);
    attr.tlength   = static_cast<uint32_t>(-1);
    attr.prebuf    = static_cast<uint32_t>(-1);
    attr.minreq    = static_cast<uint32_t>(-1);
    attr.fragsize  = fragBytes;

    const char* dev = device.empty() ? "@DEFAULT_MONITOR@" : device.c_str();
    int err = 0;
    m_pa = m_paNew(nullptr, "Sonidex", kPaStreamRecord, dev, "Desktop Audio",
                   &spec, nullptr, &attr, &err);
    if (!m_pa) {
        errOut = (m_paStrerror ? m_paStrerror(err) : "pa_simple_new failed");
        return false;
    }
    return true;
}

void PulseCapture::close() {
    if (m_pa) {
        m_paFree(m_pa);
        m_pa = nullptr;
    }
}

bool PulseCapture::read(void* dst, size_t len) {
    if (!m_pa) {
        return false;
    }
    int err = 0;
    return m_paRead(m_pa, dst, len, &err) >= 0;
}

bool PulseCapture::isSilent(const uint8_t* data, size_t len) {
    size_t i = 0;
    // Fast-path: scan 8 bytes at a time for digital zeros.
    while (i + 8 <= len) {
        uint64_t v;
        std::memcpy(&v, data + i, sizeof(v));
        if (v == 0) {
            i += 8;
            continue;
        }
        for (size_t j = 0; j < 8; j += 2) {
            int16_t s;
            std::memcpy(&s, data + i + j, sizeof(s));
            if (s > kSilenceThreshold || s < -kSilenceThreshold) {
                return false;
            }
        }
        i += 8;
    }
    while (i + 2 <= len) {
        int16_t s;
        std::memcpy(&s, data + i, sizeof(s));
        if (s > kSilenceThreshold || s < -kSilenceThreshold) {
            return false;
        }
        i += 2;
    }
    return true;
}
