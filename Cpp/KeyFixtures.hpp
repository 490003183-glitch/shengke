#pragma once
#include "Core.hpp"
namespace sk {
// Synthetic cadence, not a commercial-song accuracy benchmark.
inline Document keyFixture(MusicalKey key, double rate = 44100, int channels = 1,
                           double seconds = 16) {
    Frame count = Frame(rate * seconds);
    std::vector<float> samples(size_t(count) * channels);
    int chords[4][3] = {{0, key.minor ? 3 : 4, 7},
                        {5, key.minor ? 8 : 9, 12},
                        {7, 11, 14},
                        {0, key.minor ? 3 : 4, 7}};
    for (Frame f = 0; f < count; ++f) {
        double t = f / rate;
        int chord = std::min(3, int(t / (seconds / 4)));
        double local = std::fmod(t, seconds / 4),
               env = std::min(1., local / .02) * std::min(1., (seconds / 4 - local) / .02);
        double value = 0;
        for (int n : chords[chord]) {
            double hz = 440 * std::pow(2., (48 + key.tonic + n - 69) / 12.);
            for (int harmonic = 1; harmonic <= 3; ++harmonic)
                value += std::sin(6.283185307179586 * hz * harmonic * t) / (9 * harmonic);
        }
        for (int c = 0; c < channels; ++c)
            samples[size_t(f) * channels + c] = float(value * env * (c ? .7 : 1));
    }
    return Document::from(rate, channels, std::move(samples));
}
} // namespace sk
