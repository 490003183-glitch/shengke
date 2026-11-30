#include "BranchGraph.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sk {
double AutomationCurve::at(int64_t frame) const {
    if (points.empty())
        return value;
    auto hi = std::upper_bound(points.begin(), points.end(), frame,
                               [](int64_t f, const auto &p) { return f < p.frame; });
    if (hi == points.begin())
        return hi->value;
    if (hi == points.end())
        return points.back().value;
    const auto &a = *(hi - 1);
    return a.value + (hi->value - a.value) * double(frame - a.frame) / (hi->frame - a.frame);
}
void AutomationCurve::put(int64_t frame, double v) {
    if (frame < 0 || !std::isfinite(v))
        throw std::runtime_error("自动化节点无效。");
    auto it = std::lower_bound(points.begin(), points.end(), frame,
                               [](const auto &p, int64_t f) { return p.frame < f; });
    if (it != points.end() && it->frame == frame)
        it->value = v;
    else
        points.insert(it, {frame, v});
}
double branchGain(double db) {
    return db <= branchSilenceDB ? 0 : std::pow(10., std::min(18., db) / 20);
}
bool branchAudible(const BranchGraph &g, int i) {
    bool solo = std::any_of(g.tracks.begin(), g.tracks.end(), [](auto &t) { return t.solo; });
    return !g.tracks[i].mute && (!solo || g.tracks[i].solo);
}
std::vector<float> renderBranches(const std::vector<float> &source, double rate, int channels,
                                  const BranchGraph &g, const ProcessorFactory &factory,
                                  const std::function<void(double)> &progress,
                                  const std::function<bool()> &cancelled) {
    if (!std::isfinite(rate) || rate < 1000 || channels < 1 || channels > 2 ||
        source.size() % channels)
        throw std::runtime_error("分路音频格式无效。");
    const int64_t frames = source.size() / channels;
    auto check = [&] {
        if (cancelled && cancelled())
            throw std::runtime_error("分路处理已取消。");
    };
    std::vector<float> mix(source.size(), 0);
    for (int t = 0; t < 3; ++t) {
        check();
        if (!branchAudible(g, t)) {
            if (progress)
                progress((t + 1) / 3.);
            continue;
        }
        auto rendered = source;
        const auto &effects = g.tracks[t].effects;
        for (size_t e = 0; t && e < effects.size(); ++e) {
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
                if (progress)
                    progress((t + (e + double(at + count) / (frames + delay)) /
                                      std::max<size_t>(1, effects.size())) /
                             3.);
            }
            rendered = std::move(result);
        }
        for (int64_t f = 0; f < frames; ++f) {
            if (f % 4096 == 0)
                check();
            // Interpolate the last 6 dB into true silence rather than step at -infinity.
            double db = g.tracks[t].gain.at(f);
            double gain = branchGain(db);
            if (db > branchSilenceDB && db < -90)
                gain *= (db - branchSilenceDB) / 6;
            for (int c = 0; c < channels; ++c) {
                float &v = mix[f * channels + c];
                v += float(rendered[f * channels + c] * gain);
                if (!std::isfinite(v))
                    throw std::runtime_error("分路输出超出浮点范围，原音频未修改。");
            }
        }
        if (progress)
            progress((t + 1) / 3.);
    }
    check();
    return mix;
}
} // namespace sk
