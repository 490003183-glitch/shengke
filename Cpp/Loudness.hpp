#pragma once
#include "../ThirdParty/libebur128/ebur128.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace sk {
struct LoudnessReading {
    double momentary = -INFINITY, shortTerm = -INFINITY, integrated = -INFINITY;
    double seconds = 0;
    uint64_t epoch = 0;
    bool available = true;
};
// Playback worker only. Measures the post-edit/post-effect signal, before monitor gain.
// Histogram integration is bounded in memory; windows are queried at up to 20 Hz.
class LoudnessMeter {
    ebur128_state *state = nullptr;
    unsigned long rate;
    unsigned channels;
    uint64_t frames = 0, nextUpdate = 0;
    LoudnessReading reading;
  public:
    LoudnessMeter(double sampleRate, unsigned channels)
        : rate(std::lround(sampleRate)), channels(channels) { reset(0); }
    ~LoudnessMeter() { if (state) ebur128_destroy(&state); }
    LoudnessMeter(const LoudnessMeter &) = delete;
    LoudnessMeter &operator=(const LoudnessMeter &) = delete;
    void reset(uint64_t epoch) {
        if (state) ebur128_destroy(&state);
        state = ebur128_init(channels, rate, EBUR128_MODE_S | EBUR128_MODE_I | EBUR128_MODE_HISTOGRAM);
        frames = nextUpdate = 0;
        reading = {};
        reading.epoch = epoch;
        reading.available = state != nullptr;
    }
    void add(const float *interleaved, size_t count) {
        if (!state || !reading.available) return;
        if (ebur128_add_frames_float(state, interleaved, count) != EBUR128_SUCCESS) {
            reading.available = false;
            return; // A meter failure must not interrupt audio playback.
        }
        frames += count;
        if (frames < nextUpdate) return;
        nextUpdate = frames + std::max<unsigned long>(1, rate / 20);
        reading.seconds = double(frames) / rate;
        if (frames >= rate * .4) {
            ebur128_loudness_momentary(state, &reading.momentary);
            ebur128_loudness_global(state, &reading.integrated);
        }
        if (frames >= rate * 3)
            ebur128_loudness_shortterm(state, &reading.shortTerm);
    }
    LoudnessReading get() const { return reading; }
};
} // namespace sk
