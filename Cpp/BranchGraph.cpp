#include "BranchGraph.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sk {
static double trackGain(const BranchGraph &g, int t, int64_t f) {
    if (!branchAudible(g, t))
        return 0;
    return branchGain(g.tracks[t].faderDB) * curveGain(g.tracks[t].gain.at(f));
}
void BranchMixer::configure(const BranchGraph &g, double rate, bool immediate) {
    graph = g;
    rampLength = std::max(1, int(std::llround(rate * .01)));
    if (immediate)
        initial = true;
    ramp = rampLength;
}
std::vector<float> BranchMixer::mix(const BranchStems &stems, int channels, int64_t offset,
                                    int64_t frames, std::array<float, 3> *peaks, int64_t stemOrigin) {
    if (channels < 1 || channels > 2 || stemOrigin < 0 || offset < stemOrigin || frames < 0)
        throw std::runtime_error("分路混音范围无效。");
    for (const auto &s : stems)
        if (uint64_t(offset - stemOrigin + frames) * channels > s.size())
            throw std::runtime_error("分路试听数据不完整。");
    if (peaks)
        peaks->fill(0);
    if (initial)
        ramp = 0;
    std::vector<float> result(size_t(frames) * channels);
    for (int64_t f = 0; f < frames; ++f) {
        for (int t = 0; t < 3; ++t) {
            double target = trackGain(graph, t, offset + f);
            if (initial || !ramp)
                gains[t] = target;
            else
                gains[t] += (target - gains[t]) / ramp;
            for (int c = 0; c < channels; ++c) {
                float v = float(stems[t][(offset - stemOrigin + f) * channels + c] * gains[t]);
                result[f * channels + c] += v;
                if (peaks)
                    (*peaks)[t] = std::max((*peaks)[t], std::abs(v));
            }
        }
        initial = false;
        if (ramp)
            --ramp;
    }
    return result;
}
bool branchAudible(const BranchGraph &g, int i) {
    bool solo = std::any_of(g.tracks.begin(), g.tracks.end(), [](auto &t) { return t.solo; });
    return !g.tracks[i].mute && (!solo || g.tracks[i].solo);
}
std::vector<float> renderBranches(const std::vector<float> &source, double rate, int channels,
                                  const BranchGraph &g, const ProcessorFactory &factory,
                                  const std::function<void(double)> &progress,
                                  const std::function<bool()> &cancelled, const BranchStems *trackInputs) {
    if (!std::isfinite(rate) || rate < 1000 || channels < 1 || channels > 2 ||
        source.size() % channels)
        throw std::runtime_error("分路音频格式无效。");
    const int64_t frames = source.size() / channels;
    auto check = [&] {
        if (cancelled && cancelled())
            throw std::runtime_error("分路处理已取消。");
    };
    const int stages = g.master.empty() ? 3 : 4;
    auto process = [&](std::vector<float> rendered, const std::vector<HostedEffect> &effects, int stage) {
        for (size_t e = 0; e < effects.size(); ++e) {
            if (effects[e].bypass)
                continue;
            auto plugin = factory(effects[e], rate, channels);
            int delay = plugin->latency();
            if (delay < 0 || delay > rate * 30)
                throw std::runtime_error("插件报告的延迟无效。");
            std::vector<float> result(source.size()), input(128 * channels), output(128 * channels);
            // Flush the full latency tail, then align this insert before the next one.
            for (int64_t at = 0; at < frames + delay; at += 128) {
                check();
                int count = int(std::min<int64_t>(128, frames + delay - at));
                std::fill(input.begin(), input.end(), 0.f);
                if (at < frames)
                    std::copy_n(rendered.data() + at * channels,
                                std::min<int64_t>(count, frames - at) * channels, input.data());
                plugin->process(input.data(), output.data(), count, at, effects[e].parameters);
                if (plugin->latency() != delay)
                    throw std::runtime_error("插件在处理时改变延迟，请使用固定延迟设置后重试。");
                for (int n = 0; n < count; ++n)
                    for (int c = 0; c < channels; ++c) {
                        float v = output[n * channels + c];
                        if (!std::isfinite(v))
                            throw std::runtime_error("插件输出无效，原音频未修改。");
                        if (at + n >= delay && at + n - delay < frames)
                            result[(at + n - delay) * channels + c] = v;
                    }
                if (progress) progress((stage + (e + double(at + count) / (frames + delay)) / effects.size()) / stages);
            }
            rendered = std::move(result);
        }
        return rendered;
    };
    std::vector<float> mix(source.size(), 0);
    for (int t = 0; t < 3; ++t) {
        check();
        if (!branchAudible(g, t)) {
            if (progress)
                progress(double(t + 1) / stages);
            continue;
        }
        const auto &trackSource = trackInputs && !(*trackInputs)[t].empty() ? (*trackInputs)[t] : source;
        if (trackSource.size() != source.size()) throw std::runtime_error("固化轨长度不匹配。");
        auto rendered = process(trackSource, g.tracks[t].effects, t);
        for (int64_t f = 0; f < frames; ++f) {
            if (f % 4096 == 0)
                check();
            // Interpolate the last 6 dB into true silence rather than step at -infinity.
            double gain = trackGain(g, t, f);
            for (int c = 0; c < channels; ++c) {
                float &v = mix[f * channels + c];
                v += float(rendered[f * channels + c] * gain);
                if (!std::isfinite(v))
                    throw std::runtime_error("分路输出超出浮点范围，原音频未修改。");
            }
        }
        if (progress)
            progress(double(t + 1) / stages);
    }
    check();
    return process(std::move(mix), g.master, 3);
}
} // namespace sk
