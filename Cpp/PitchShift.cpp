#include "PitchShift.hpp"
#include "PeakProtection.hpp"
#include "signalsmith-stretch.h"
#include <deque>
#include <map>

namespace sk {
struct PitchStream::Impl {
    Document source;
    std::function<std::vector<float>(Range)> liveReader;
    std::vector<PitchOperation> plan;
    std::unique_ptr<signalsmith::stretch::SignalsmithStretch<float>> stretch;
    std::unique_ptr<OversampledPitchLimiter> limiter;
    std::vector<std::vector<float>> input, output;
    std::deque<float> limited;
    std::map<Frame, double> caps;
    Range gainRange;
    double gainDB, gainFadeMS;
    size_t active = SIZE_MAX;
    Frame nextOutput = -1, inputFrame = 0, stretchLatency = 0, cacheStart = 0, cacheEnd = 0;
    std::atomic<Frame> processed{0};
    static constexpr int block = 4096;
    Impl(Document d, const std::vector<PitchOperation> &ops, Range gainRange, double gainDB,
         double gainFadeMS, std::function<std::vector<float>(Range)> reader)
        : source(std::move(d)), liveReader(std::move(reader)), gainRange(gainRange), gainDB(gainDB),
          gainFadeMS(gainFadeMS) {
        plan = allowedPitchPlan(source, ops);
        plan.erase(
            std::remove_if(plan.begin(), plan.end(), [](auto &op) { return op.semitones == 0; }),
            plan.end());
        input.assign(source.channels, std::vector<float>(block));
        output = input;
    }
    std::vector<float> read(Range r) const {
        auto v = liveReader ? liveReader(r) : source.samples(r);
        if (gainDB != 0)
            for (Frame f = r.begin; f < r.end; ++f) {
                float g = gainMultiplier(f, gainRange, gainDB, source.rate, gainFadeMS);
                for (int c = 0; c < source.channels; ++c)
                    v[size_t(f - r.begin) * source.channels + c] *= g;
            }
        return v;
    }
    void seek(size_t index, Frame cursor) {
        active = index;
        nextOutput = cursor;
        stretch = std::make_unique<signalsmith::stretch::SignalsmithStretch<float>>(0);
        stretch->configure(source.channels, int(source.rate * .12), int(source.rate * .015));
        stretch->setTransposeSemitones(float(plan[index].semitones));
        stretchLatency = stretch->inputLatency() + stretch->outputLatency();
        limiter = std::make_unique<OversampledPitchLimiter>(source.rate, source.channels);
        Frame tile = (cursor - plan[index].range.begin) / peakGuardTile;
        cacheStart = cacheEnd =
            std::max(plan[index].range.begin,
                     plan[index].range.begin + (tile - 2) * peakGuardTile - truePeakRadius);
        Frame warm =
            2 * stretchLatency + Frame(std::ceil(source.rate * .36)) + limiter->latencyFrames();
        Frame originalStart = std::max<Frame>(0, plan[index].range.begin - warm);
        inputFrame = std::max(originalStart, cacheStart - warm);
        Frame hop = std::max<Frame>(1, int(source.rate * .015));
        inputFrame -= (inputFrame - originalStart) % hop;
        limited.clear();
        caps.clear();
    }
    void ensure(Frame through, const std::function<bool()> &cancelled) {
        const auto &op = plan[active];
        through = std::min(through, op.range.end);
        Frame latency = stretchLatency + limiter->latencyFrames();
        Frame fade = std::min<Frame>(llround(source.rate * .015), op.range.size() / 2);
        while (cacheEnd < through) {
            if (cancelled && cancelled())
                throw std::runtime_error("转调已取消。");
            int n = int(std::min<Frame>(block, through + latency - inputFrame));
            if (n <= 0)
                throw std::runtime_error("移调处理位置无效，原音频未修改。");
            Frame from = std::min(source.frames(), inputFrame),
                  to = std::min(source.frames(), inputFrame + n);
            auto raw = read({from, to});
            for (int c = 0; c < source.channels; ++c) {
                std::fill_n(input[c].data(), n, 0.f);
                for (Frame i = 0; i < to - from; ++i)
                    input[c][size_t(i)] = raw[size_t(i) * source.channels + c];
            }
            stretch->process(input, n, output, n);
            Frame dryStart = std::clamp<Frame>(inputFrame - stretchLatency, 0, source.frames());
            Frame dryEnd = std::clamp<Frame>(inputFrame + n - stretchLatency, 0, source.frames());
            auto dry = read({dryStart, dryEnd});
            std::vector<float> mixed(size_t(n) * source.channels);
            for (int i = 0; i < n; ++i) {
                Frame frame = inputFrame + i - stretchLatency;
                double mix = frame >= op.range.begin && frame < op.range.end ? 1 : 0;
                if (mix && fade > 0) {
                    Frame edge = fade;
                    if (op.range.begin > 0 && frame < op.range.begin + fade)
                        edge = frame - op.range.begin;
                    if (op.range.end < source.frames() && frame >= op.range.end - fade)
                        edge = std::min(edge, op.range.end - 1 - frame);
                    if (edge < fade)
                        mix = fade > 1 ? .5 - .5 * std::cos(3.141592653589793 * edge / (fade - 1))
                                       : 0;
                }
                for (int c = 0; c < source.channels; ++c) {
                    float original = frame >= dryStart && frame < dryEnd
                                         ? dry[size_t(frame - dryStart) * source.channels + c]
                                         : 0;
                    float wet = output[c][i];
                    if (!std::isfinite(wet))
                        throw std::runtime_error("移调输出无效，原音频未修改。");
                    mixed[size_t(i) * source.channels + c] =
                        float(original * (1 - mix) + wet * mix);
                }
            }
            // Blend first: original high edge samples must not bypass protection.
            auto protectedSamples = limiter->process(mixed);
            for (int i = 0; i < n; ++i) {
                Frame frame = inputFrame + i - latency;
                if (frame < cacheStart || frame >= op.range.end)
                    continue;
                if (frame != cacheEnd)
                    throw std::runtime_error("移调缓冲位置无效，原音频未修改。");
                for (int c = 0; c < source.channels; ++c)
                    limited.push_back(protectedSamples[size_t(i) * source.channels + c]);
                ++cacheEnd;
            }
            inputFrame += n;
            processed.fetch_add(n, std::memory_order_relaxed);
        }
    }
    float sample(Frame frame, int channel) const {
        const auto &range = plan[active].range;
        if (frame < range.begin || frame >= range.end)
            return 0;
        if (frame < cacheStart || frame >= cacheEnd)
            throw std::runtime_error("移调校验缓冲不足。");
        return limited[size_t(frame - cacheStart) * source.channels + channel];
    }
    double cap(Frame tile, const std::function<bool()> &cancelled) {
        auto range = plan[active].range;
        tile = std::clamp<Frame>(tile, 0, (range.size() - 1) / peakGuardTile);
        if (auto it = caps.find(tile); it != caps.end())
            return it->second;
        Range r{range.begin + tile * peakGuardTile,
                std::min(range.end, range.begin + (tile + 1) * peakGuardTile)};
        ensure(r.end + truePeakRadius, cancelled);
        double peak =
            reconstructedPeak([&](Frame f, int c) { return sample(f, c); }, r, source.channels);
        double maximum = 0;
        for (Frame f = std::max(range.begin, r.begin - truePeakRadius);
             f < std::min(range.end, r.end + truePeakRadius); ++f)
            for (int c = 0; c < source.channels; ++c)
                maximum = std::max(maximum, double(std::abs(sample(f, c))));
        double value = peakGuardCap(peak, maximum);
        caps[tile] = value;
        return value;
    }
    float finalSample(Frame frame, int channel, const std::function<bool()> &cancelled) {
        auto range = plan[active].range;
        if (frame < range.begin || frame >= range.end)
            return 0;
        Frame tile = (frame - range.begin) / peakGuardTile;
        double centre = cap(tile, cancelled);
        double a = std::min(cap(tile - 1, cancelled), centre),
               b = std::min(centre, cap(tile + 1, cancelled));
        double x = double((frame - range.begin) % peakGuardTile) / peakGuardTile;
        double g = a + (b - a) * (.5 - .5 * std::cos(3.141592653589793 * x));
        return float(sample(frame, channel) * g);
    }
    std::vector<float> render(Range range, const std::function<bool()> &cancelled) {
        source.check(range);
        auto values = read(range);
        for (size_t index = 0; index < plan.size(); ++index) {
            auto op = plan[index];
            Range part{std::max(range.begin, op.range.begin), std::min(range.end, op.range.end)};
            if (part.end <= part.begin)
                continue;
            if (cancelled && cancelled())
                throw std::runtime_error("播放已停止。");
            if (active != index || nextOutput != part.begin)
                seek(index, part.begin);
            // Fixed tiles share FIR/limiter state and smooth guard gain across caller blocks.
            for (Frame begin = part.begin; begin < part.end; begin += peakGuardTile) {
                if (cancelled && cancelled())
                    throw std::runtime_error("转调已取消。");
                Frame end = std::min(part.end, begin + peakGuardTile);
                Range context{begin - truePeakRadius, end + truePeakRadius};
                std::vector<float> final(size_t(context.size()) * source.channels);
                for (Frame f = context.begin; f < context.end; ++f)
                    for (int c = 0; c < source.channels; ++c)
                        final[size_t(f - context.begin) * source.channels + c] =
                            finalSample(f, c, cancelled);
                double measured = reconstructedPeak(
                    [&](Frame f, int c) {
                        return final[size_t(f - context.begin) * source.channels + c];
                    },
                    {begin, end}, source.channels);
                if (!std::isfinite(measured) || measured > pitchPeakCeiling + 1e-6)
                    throw std::runtime_error("音频处理校验失败，原音频未修改。");
                for (Frame f = begin; f < end; ++f)
                    for (int c = 0; c < source.channels; ++c)
                        values[size_t(f - range.begin) * source.channels + c] =
                            final[size_t(f - context.begin) * source.channels + c];
                Frame tile = (end - op.range.begin) / peakGuardTile;
                Frame retain = std::max(
                    op.range.begin, op.range.begin + (tile - 3) * peakGuardTile - truePeakRadius);
                while (cacheStart < retain && cacheStart < cacheEnd) {
                    for (int c = 0; c < source.channels; ++c)
                        limited.pop_front();
                    ++cacheStart;
                }
                auto it = caps.begin();
                while (it != caps.end() && it->first < tile - 3)
                    it = caps.erase(it);
            }
            nextOutput = part.end;
        }
        return values;
    }
};
PitchStream::PitchStream(Document d, const std::vector<PitchOperation> &p, Range r, double db,
                         double fade, std::function<std::vector<float>(Range)> reader)
    : impl(std::make_unique<Impl>(std::move(d), p, r, db, fade, std::move(reader))) {}
PitchStream::~PitchStream() = default;
std::vector<float> PitchStream::render(Range r, const std::function<bool()> &c) {
    return impl->render(r, c);
}
Frame PitchStream::processedFrames() const {
    return impl->processed.load(std::memory_order_relaxed);
}
Document transpose(const Document &d, Range r, double semitones,
                   const std::function<bool()> &cancelled) {
    d.check(r);
    if (!std::isfinite(semitones) || semitones < -24 || semitones > 24)
        throw std::runtime_error("转调范围为 −24 至 +24 半音，可输入小数。");
    if (r.empty() || semitones == 0)
        return d;
    PitchStream stream(d, {{r, semitones}});
    std::vector<Piece> pieces;
    for (Frame at = r.begin; at < r.end; at += peakGuardTile) {
        auto chunk =
            Document::from(d.rate, d.channels,
                           stream.render({at, std::min(r.end, at + peakGuardTile)}, cancelled));
        pieces.insert(pieces.end(), chunk.pieces.begin(), chunk.pieces.end());
    }
    if (cancelled && cancelled())
        throw std::runtime_error("转调已取消。");
    auto result = d.replace(r, pieces);
    result.markers = d.markers;
    return result;
}
} // namespace sk
