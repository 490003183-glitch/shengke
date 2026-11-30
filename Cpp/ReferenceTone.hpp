#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace sk {
// UI writes atomics; only the audio render thread touches oscillator/envelope state.
// One octave C4–B4, equal temperament, A4 = 440 Hz. Pure reference tones, no sample library.
class ReferenceTone {
    static constexpr double pi = 3.14159265358979323846;
    double rate_, gain_ = 0;
    std::array<double, 12> phase_{}, envelope_{};
    std::atomic<int> note_{-1};
    std::atomic<float> level_{1};
    std::atomic<uint64_t> rendered_{0};

  public:
    explicit ReferenceTone(double sampleRate = 48000) : rate_(sampleRate) {}
    static double frequency(int note) {
        return 440 * std::pow(2., (note - 9) / 12.);
    }
    void press(int note) {
        note_.store(note >= 0 && note < 12 ? note : -1);
    }
    void release() {
        note_.store(-1);
    }
    int note() const {
        return note_.load();
    }
    void level(float value) {
        level_.store(std::isfinite(value) ? std::clamp(value, 0.f, 2.f) : 0.f);
    }
    uint64_t renderedFrames() const {
        return rendered_.load();
    }
    void render(float *output, uint32_t frames) {
        const int held = note_.load();
        const double level = level_.load(), attack = 1 / (.005 * rate_),
                     release = 1 / (.012 * rate_);
        std::array<double, 12> step;
        for (int n = 0; n < 12; ++n)
            step[n] = 2 * pi * frequency(n) / rate_;
        for (uint32_t f = 0; f < frames; ++f) {
            double sample = 0;
            gain_ += std::clamp(level - gain_, -attack, attack);
            for (int n = 0; n < 12; ++n) {
                if (n == held && envelope_[n] == 0)
                    phase_[n] = 0;
                envelope_[n] = std::clamp(envelope_[n] + (n == held ? attack : -release), 0., 1.);
                if (envelope_[n] == 0)
                    continue;
                sample += std::sin(phase_[n]) * envelope_[n];
                phase_[n] += step[n];
                if (phase_[n] >= 2 * pi)
                    phase_[n] -= 2 * pi;
            }
            output[f] = float(sample * gain_ * .12);
        }
        rendered_.fetch_add(frames);
    }
};
} // namespace sk
