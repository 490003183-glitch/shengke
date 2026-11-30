#include "PitchShift.hpp"
#include "signalsmith-stretch.h"

namespace sk {
Document transpose(const Document &d, Range r, double semitones,
                   const std::function<bool()> &cancelled) {
    d.check(r);
    if (!std::isfinite(semitones) || semitones < -24 || semitones > 24)
        throw std::runtime_error("转调范围为 −24 至 +24 半音，可输入小数。");
    if (r.empty() || semitones == 0)
        return d;

    signalsmith::stretch::SignalsmithStretch<float> stretch(0);
    // Keep the default 120 ms analysis window, with twice the overlap for offline pitch accuracy.
    stretch.configure(d.channels, int(d.rate * .12), int(d.rate * .015));
    stretch.setTransposeSemitones(float(semitones));
    const Frame latency = stretch.inputLatency() + stretch.outputLatency();
    // Warm up on neighbouring audio when editing a selection. At file edges, use zero padding.
    const Frame start = std::max<Frame>(0, r.begin - 2 * latency);
    const Frame total = r.end - start + latency;
    constexpr int block = 4096;
    std::vector<std::vector<float>> input(d.channels, std::vector<float>(block));
    auto output = input;
    std::vector<float> wet(size_t(r.size()) * d.channels);
    for (Frame offset = 0; offset < total; offset += block) {
        if (cancelled && cancelled())
            throw std::runtime_error("转调已取消。");
        int n = int(std::min<Frame>(block, total - offset));
        Frame from = std::min(d.frames(), start + offset);
        Frame to = std::min(d.frames(), start + offset + n);
        auto values = d.samples({from, to});
        for (int c = 0; c < d.channels; ++c) {
            std::fill_n(input[c].data(), n, 0.f);
            for (Frame i = 0; i < to - from; ++i)
                input[c][size_t(i)] = values[size_t(i) * d.channels + c];
        }
        stretch.process(input, n, output, n);
        // Drop the engine's input+output latency, including its complete padded tail.
        for (int i = 0; i < n; ++i) {
            Frame frame = start + offset + i - latency;
            if (frame >= r.begin && frame < r.end)
                for (int c = 0; c < d.channels; ++c) {
                    float value = output[c][i];
                    if (!std::isfinite(value))
                        throw std::runtime_error("转调输出无效，原音频未修改。");
                    wet[size_t(frame - r.begin) * d.channels + c] = value;
                }
        }
    }
    // Only internal selection edges blend to the original; outside samples remain exact.
    const Frame fade = std::min<Frame>(llround(d.rate * .015), r.size() / 2);
    if (fade > 0) {
        auto blend = [&](Range edge, bool reverse) {
            auto dry = d.samples(edge);
            for (Frame i = 0; i < edge.size(); ++i) {
                double t = fade > 1 ? double(reverse ? fade - 1 - i : i) / (fade - 1) : 0;
                float mix = float(.5 - .5 * cos(3.141592653589793 * t));
                for (int c = 0; c < d.channels; ++c) {
                    auto at = size_t(edge.begin - r.begin + i) * d.channels + c;
                    wet[at] = dry[size_t(i) * d.channels + c] * (1 - mix) + wet[at] * mix;
                }
            }
        };
        if (r.begin > 0)
            blend({r.begin, r.begin + fade}, false);
        if (r.end < d.frames())
            blend({r.end - fade, r.end}, true);
    }
    auto shifted = Document::from(d.rate, d.channels, std::move(wet));
    auto result = d.replace(r, shifted.pieces);
    result.markers = d.markers;
    return result;
}
} // namespace sk
