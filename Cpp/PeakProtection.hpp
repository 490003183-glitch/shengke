#pragma once
#include "Core.hpp"

namespace sk {
// Shared, fixed settings for offline and streaming pitch protection. No makeup gain.
constexpr double pitchPeakCeiling = 0.8912509381337456; // -1 dBTP
class OversampledPitchLimiter {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    OversampledPitchLimiter(double rate, int channels);
    ~OversampledPitchLimiter();
    Frame latencyFrames() const;
    std::vector<float> process(const std::vector<float> &interleaved);
};
// 16x windowed-sinc reconstruction of the FINAL base-rate samples, not limiter input.
constexpr int truePeakRadius = 24;
double reconstructedPeak(const std::function<float(Frame, int)> &, Range, int channels);
double reconstructionMoment();
constexpr Frame peakGuardTile = 2048;
// Conservative local allowance for the continuously differentiable gain envelope.
double peakGuardCap(double peak, double maxSample);
} // namespace sk
