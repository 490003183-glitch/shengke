#include "PeakProtection.hpp"
#include "../ThirdParty/signalsmith-basics/include/signalsmith-basics/limiter.h"
#include <array>
#include <limits>

namespace sk {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr int oversample = 4, radius = 16;
double sincWindow(double x, int r) {
    if (std::abs(x) >= r)
        return 0;
    double sinc = std::abs(x) < 1e-12 ? 1 : std::sin(pi * x) / (pi * x);
    return sinc * (.42 + .5 * std::cos(pi * x / r) + .08 * std::cos(2 * pi * x / r));
}
const auto &detectorKernel() {
    static const auto kernel = [] {
        std::array<std::array<double, truePeakRadius * 2 + 1>, 16> k{};
        for (int p = 0; p < 16; ++p) {
            double sum = 0;
            for (int i = -truePeakRadius; i <= truePeakRadius; ++i)
                sum += k[p][i + truePeakRadius] = sincWindow(i - p / 16., truePeakRadius);
            for (double &v : k[p])
                v /= sum;
        }
        return k;
    }();
    return kernel;
}
} // namespace
struct OversampledPitchLimiter::Impl {
    int channels, upAt = 0, downAt = 0, downPhase;
    Frame latency;
    std::array<std::array<double, radius * 2 + 1>, oversample> upKernel{};
    std::array<double, radius * 2 * oversample + 1> downKernel{};
    std::vector<std::vector<float>> upHistory, downHistory;
    signalsmith::basics::LimiterFloat limiter;
    Impl(double rate, int ch) : channels(ch), limiter(30) {
        limiter.inputGain = 1;
        limiter.outputLimit = pitchPeakCeiling;
        limiter.attackMs = 5;
        limiter.holdMs = 1;
        limiter.releaseMs = 60;
        limiter.smoothingStages = 1;
        limiter.linkChannels = 1;
        if (!limiter.configure(rate * oversample, 4096 * oversample, ch, ch))
            throw std::runtime_error("峰值处理初始化失败，原音频未修改。");
        // Account for both linear-phase FIRs plus the limiter, including fractional
        // base-rate latency. Selecting the matching decimator phase removes it exactly.
        int total = radius * 2 * oversample + limiter.latencySamples();
        downPhase = total % oversample;
        latency = (total - downPhase) / oversample;
        upHistory.assign(ch, std::vector<float>(radius * 2 + 1));
        downHistory.assign(ch, std::vector<float>(downKernel.size()));
        for (int p = 0; p < oversample; ++p) {
            double sum = 0;
            for (int i = 0; i <= radius * 2; ++i)
                sum += upKernel[p][i] = sincWindow(i + p / double(oversample) - radius, radius);
            for (auto &v : upKernel[p])
                v /= sum;
        }
        double sum = 0;
        for (size_t i = 0; i < downKernel.size(); ++i)
            sum += downKernel[i] = sincWindow(double(i) / oversample - radius, radius) / oversample;
        for (auto &v : downKernel)
            v /= sum;
    }
    std::vector<float> process(const std::vector<float> &v) {
        if (v.size() % channels)
            throw std::runtime_error("峰值处理声道长度无效。");
        size_t frames = v.size() / channels;
        std::vector<std::vector<float>> up(channels, std::vector<float>(frames * oversample)),
            limited = up;
        for (size_t n = 0; n < frames; ++n) {
            for (int c = 0; c < channels; ++c) {
                float value = v[n * channels + c];
                if (!std::isfinite(value))
                    throw std::runtime_error("移调输出无效，原音频未修改。");
                upHistory[c][upAt] = value;
                for (int p = 0; p < oversample; ++p) {
                    double value = 0;
                    for (int k = 0; k <= radius * 2; ++k)
                        value += upHistory[c][(upAt - k + int(upHistory[c].size())) %
                                              upHistory[c].size()] *
                                 upKernel[p][k];
                    up[c][n * oversample + p] = float(value);
                }
            }
            upAt = (upAt + 1) % upHistory[0].size();
        }
        if (frames)
            limiter.process(up, limited, frames * oversample);
        std::vector<float> out(v.size());
        for (size_t n = 0; n < frames * oversample; ++n) {
            for (int c = 0; c < channels; ++c) {
                downHistory[c][downAt] = limited[c][n];
                if (n % oversample == size_t(downPhase)) {
                    double value = 0;
                    for (size_t k = 0; k < downKernel.size(); ++k)
                        value +=
                            downHistory[c][(downAt - k + downKernel.size()) % downKernel.size()] *
                            downKernel[k];
                    if (!std::isfinite(value) ||
                        std::abs(value) > std::numeric_limits<float>::max())
                        throw std::runtime_error("音频处理输出无效，原音频未修改。");
                    out[(n / oversample) * channels + c] = float(value);
                }
            }
            downAt = (downAt + 1) % downKernel.size();
        }
        return out;
    }
};
OversampledPitchLimiter::OversampledPitchLimiter(double rate, int channels)
    : impl(std::make_unique<Impl>(rate, channels)) {}
OversampledPitchLimiter::~OversampledPitchLimiter() = default;
Frame OversampledPitchLimiter::latencyFrames() const {
    return impl->latency;
}
std::vector<float> OversampledPitchLimiter::process(const std::vector<float> &v) {
    return impl->process(v);
}
double reconstructedPeak(const std::function<float(Frame, int)> &at, Range range, int channels) {
    double peak = 0;
    const auto &kernel = detectorKernel();
    for (Frame n = range.begin; n < range.end; ++n)
        for (int c = 0; c < channels; ++c) {
            std::array<float, truePeakRadius * 2 + 1> samples;
            for (int k = -truePeakRadius; k <= truePeakRadius; ++k)
                samples[k + truePeakRadius] = at(n + k, c);
            for (int p = 0; p < 16; ++p) {
                double value = 0;
                for (size_t k = 0; k < samples.size(); ++k)
                    value += samples[k] * kernel[p][k];
                peak = std::max(peak, std::abs(value));
            }
        }
    return peak;
}
double reconstructionMoment() {
    static const double moment = [] {
        double maximum = 0;
        const auto &kernel = detectorKernel();
        for (int p = 0; p < 16; ++p) {
            double sum = 0;
            for (int k = -truePeakRadius; k <= truePeakRadius; ++k)
                sum += std::abs(kernel[p][k + truePeakRadius]) * std::abs(k - p / 16.);
            maximum = std::max(maximum, sum);
        }
        return maximum;
    }();
    return moment;
}
double peakGuardCap(double peak, double maxSample) {
    // For y[n]=x[n]*g[n], reconstruction error from gain variation is bounded by
    // max|g'| * sum|h[k]*x[n+k]*k|. Cosine interpolation between tile nodes has
    // max|g'| <= pi/(2*tile). This covers final gain modulation, not just pre-gain peaks.
    // The additional 0.08 dB margin covers dense-phase/quantisation tolerance.
    double budget = pitchPeakCeiling * std::pow(10., -.08 / 20) -
                    pi / (2 * peakGuardTile) * maxSample * reconstructionMoment();
    if (peak <= 0)
        return 1;
    return std::clamp(budget / peak, 0., 1.);
}
} // namespace sk
