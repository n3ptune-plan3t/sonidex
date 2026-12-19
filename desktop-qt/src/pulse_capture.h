#pragma once

#include <cstdint>
#include <string>

// Minimal PulseAudio simple ABI subset loaded via dlopen("libpulse-simple.so.0")
// so the Qt6 streamer compiles with zero extra -dev headers and never crashes
// if PulseAudio/PipeWire is absent.
enum class LatencyProfile : int {
    LowLatency   = 0, // 10 ms (480 frames)
    Balanced     = 1, // 20 ms (960 frames)
    BatterySaver = 2, // 40 ms (1920 frames)
};

inline uint32_t profileFrames(LatencyProfile p) {
    switch (p) {
    case LatencyProfile::Balanced:     return 960;
    case LatencyProfile::BatterySaver: return 1920;
    default:                           return 480;
    }
}

class PulseCapture {
public:
    static constexpr uint32_t kSampleRate = 48000;
    static constexpr uint8_t  kChannels   = 2;
    static constexpr size_t   kFrameBytes = 4; // S16LE stereo

    PulseCapture() = default;
    ~PulseCapture();

    PulseCapture(const PulseCapture&) = delete;
    PulseCapture& operator=(const PulseCapture&) = delete;

    // Opens a recording stream against device (empty => "@DEFAULT_MONITOR@").
    bool open(const std::string& device, LatencyProfile profile, std::string& errOut);
    void close();

    // Blocking read of exactly len bytes. Returns false on error.
    bool read(void* dst, size_t len);

    bool isOpen() const { return m_pa != nullptr; }

    // Checks whether all S16LE samples in data are inaudible (|s| <= 4).
    static bool isSilent(const uint8_t* data, size_t len);

private:
    bool loadLibrary(std::string& errOut);

    void* m_lib = nullptr;
    void* m_pa  = nullptr;

    void* (*m_paNew)(const char*, const char*, int, const char*, const char*,
                     const void*, const void*, const void*, int*) = nullptr;
    int   (*m_paRead)(void*, void*, size_t, int*) = nullptr;
    void  (*m_paFree)(void*) = nullptr;
    const char* (*m_paStrerror)(int) = nullptr;
};
