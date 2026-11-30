#include "ParallelProcessing.hpp"
#include <iomanip>
#include <sstream>

namespace sk {
void validateParallel(const ParallelSettings &s) {
    auto valid = [](double v, double lo, double hi) {
        return std::isfinite(v) && v >= lo && v <= hi;
    };
    auto &c = s.compressor;
    if (s.effect != "compressor")
        throw std::runtime_error("尚未支持这个 B 路效果。");
    if (!valid(c.thresholdDB, -60, 0) || !valid(c.ratio, 1, 20) || !valid(c.attackMS, .1, 200) ||
        !valid(c.releaseMS, 10, 2000) || !valid(c.kneeDB, 0, 24) || !valid(c.makeupDB, -24, 24) ||
        !valid(s.mix, 0, 1) || !valid(s.outputDB, -60, 12))
        throw std::runtime_error("分路参数超出范围，请检查数值。");
}
ParallelParameters encodeParallel(const ParallelSettings &s) {
    validateParallel(s);
    ParallelParameters p{{"schema", "1"}, {"effect", s.effect}};
    auto add = [&](const char *key, double v) {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(17) << v;
        p[key] = out.str();
    };
    add("mix", s.mix);
    add("output_db", s.outputDB);
    add("threshold_db", s.compressor.thresholdDB);
    add("ratio", s.compressor.ratio);
    add("attack_ms", s.compressor.attackMS);
    add("release_ms", s.compressor.releaseMS);
    add("knee_db", s.compressor.kneeDB);
    add("makeup_db", s.compressor.makeupDB);
    return p;
}
ParallelSettings decodeParallel(const ParallelParameters &p) {
    if (p.size() != 10 || p.at("schema") != "1")
        throw std::runtime_error("分路参数版本不受支持。");
    ParallelSettings s;
    s.effect = p.at("effect");
    auto get = [&](const char *key) {
        std::istringstream in(p.at(key));
        in.imbue(std::locale::classic());
        double v;
        if (!(in >> v) || in.peek() != std::char_traits<char>::eof())
            throw std::runtime_error("分路参数无效。");
        return v;
    };
    s.mix = get("mix");
    s.outputDB = get("output_db");
    s.compressor = {get("threshold_db"), get("ratio"),   get("attack_ms"),
                    get("release_ms"),   get("knee_db"), get("makeup_db")};
    validateParallel(s);
    return s;
}
double compressionReduction(double inputDB, const CompressorSettings &c) {
    double over = inputDB - c.thresholdDB, slope = 1 - 1 / c.ratio;
    if (c.kneeDB > 0 && over > -c.kneeDB / 2 && over < c.kneeDB / 2) {
        double x = over + c.kneeDB / 2;
        return slope * x * x / (2 * c.kneeDB);
    }
    return over >= c.kneeDB / 2 ? slope * over : 0;
}
bool parallelIsIdentity(const ParallelSettings &s) {
    validateParallel(s);
    return s.outputDB == 0 &&
           (s.mix == 0 || (s.compressor.ratio == 1 && s.compressor.makeupDB == 0));
}
void ParallelProcessor::Ramp::reset(double v) {
    value = target = v;
    step = 0;
    remaining = 0;
}
void ParallelProcessor::Ramp::to(double v, Frame frames) {
    if (v == target)
        return;
    target = v;
    remaining = frames;
    step = (target - value) / std::max<Frame>(1, frames);
}
double ParallelProcessor::Ramp::next() {
    if (remaining > 0) {
        value += step;
        if (--remaining == 0)
            value = target;
    }
    return value;
}
void ParallelProcessor::configure(const ParallelSettings &s, ParallelAudition mode, bool smooth) {
    validateParallel(s);
    Frame ramp = std::max<Frame>(1, llround(source.rate * .02));
    auto put = [&](Ramp &r, double value) {
        if (smooth)
            r.to(value, ramp);
        else
            r.reset(value);
    };
    put(threshold, s.compressor.thresholdDB);
    put(ratio, s.compressor.ratio);
    put(knee, s.compressor.kneeDB);
    put(attack, std::exp(-1 / (source.rate * s.compressor.attackMS * .001)));
    put(release, std::exp(-1 / (source.rate * s.compressor.releaseMS * .001)));
    put(makeup, std::pow(10., s.compressor.makeupDB / 20));
    double blend = mode == ParallelAudition::Dry ? 0 : mode == ParallelAudition::Wet ? 1 : s.mix;
    put(dry, 1 - blend);
    put(wet, blend);
    put(output, std::pow(10., s.outputDB / 20));
}
void ParallelProcessor::detect(double level) {
    CompressorSettings c;
    c.thresholdDB = threshold.next();
    c.ratio = ratio.next();
    c.kneeDB = knee.next();
    double target = compressionReduction(20 * std::log10(std::max(level, 1e-12)), c);
    double a = attack.next(), r = release.next(), coefficient = target > reduction ? a : r;
    reduction = coefficient * reduction + (1 - coefficient) * target;
}
ParallelProcessor::ParallelProcessor(Document d, Range r, const ParallelSettings &s,
                                     ParallelAudition mode, const std::function<bool()> &cancelled)
    : source(std::move(d)), range(r), cursor(r.begin),
      lookahead(std::max<Frame>(1, llround(source.rate * .003))) {
    source.check(range);
    validateParallel(s);
    configure(s, mode, false);
    // Warm the envelope on preceding audio. The effect emits each frame after its lookahead;
    // reading the sidechain ahead compensates that latency while A and B stay at the same source
    // frame.
    Frame start = std::max<Frame>(-lookahead,
                                  range.begin - Frame(source.rate * s.compressor.releaseMS * .008));
    for (Frame at = start; at < range.begin; at += 4096) {
        if (cancelled && cancelled())
            throw std::runtime_error("分路处理已取消。");
        Frame n = std::min<Frame>(4096, range.begin - at);
        Frame from = std::min(source.frames(), at + lookahead),
              to = std::min(source.frames(), at + n + lookahead);
        auto data = source.samples({from, to});
        for (Frame f = 0; f < n; ++f) {
            double level = 0;
            if (f < to - from)
                for (int c = 0; c < source.channels; ++c)
                    level =
                        std::max(level, std::abs(double(data[size_t(f) * source.channels + c])));
            detect(level);
        }
    }
}
void ParallelProcessor::set(const ParallelSettings &s, ParallelAudition mode) {
    configure(s, mode, true);
}
ParallelBlock ParallelProcessor::render(Frame requested) {
    if (requested < 0)
        throw std::runtime_error("分路处理块长度无效。");
    Frame n = std::min(requested, range.end - cursor);
    auto data = source.samples({cursor, std::min(source.frames(), cursor + n + lookahead)});
    ParallelBlock block;
    block.samples.resize(size_t(n) * source.channels);
    Frame available = data.size() / source.channels;
    Frame fade = std::min<Frame>(llround(source.rate * .015), range.size() / 2);
    for (Frame f = 0; f < n; ++f) {
        double level = 0;
        if (f + lookahead < available)
            for (int c = 0; c < source.channels; ++c)
                level = std::max(
                    level, std::abs(double(data[size_t(f + lookahead) * source.channels + c])));
        detect(level);
        block.reductionDB = std::max(block.reductionDB, reduction);
        double wetGain = std::pow(10., -reduction / 20) * makeup.next();
        double a = dry.next(), b = wet.next(), out = output.next(), edge = 1;
        Frame frame = cursor + f;
        if (fade > 0) {
            auto weight = [&](Frame i) {
                return fade > 1 ? .5 - .5 * std::cos(3.141592653589793 * double(i) / (fade - 1))
                                : 0.;
            };
            if (range.begin > 0 && frame < range.begin + fade)
                edge = weight(frame - range.begin);
            if (range.end < source.frames() && frame >= range.end - fade)
                edge = weight(range.end - 1 - frame);
        }
        for (int c = 0; c < source.channels; ++c) {
            size_t index = size_t(f) * source.channels + c;
            float original = data[index];
            // Linear blend: 50% means equal amplitudes, never an equal-power +3 dB boost.
            double processed = original * (a + b * wetGain) * out;
            float value = float(original + (processed - original) * edge);
            if (!std::isfinite(value))
                throw std::runtime_error("分路输出无效，原音频未修改。");
            block.samples[index] = value;
            block.peaks[c] = std::max(block.peaks[c], std::abs(value));
        }
    }
    cursor += n;
    return block;
}
Document parallelProcess(const Document &d, Range r, const ParallelSettings &s,
                         const std::function<bool()> &cancelled,
                         const std::function<void(double)> &progress) {
    d.check(r);
    validateParallel(s);
    if (cancelled && cancelled())
        throw std::runtime_error("分路处理已取消。");
    if (r.empty() || parallelIsIdentity(s)) {
        if (progress)
            progress(1);
        return d;
    }
    ParallelProcessor processor(d, r, s, ParallelAudition::Mix, cancelled);
    std::vector<float> result;
    result.reserve(size_t(r.size()) * d.channels);
    while (processor.position() < r.end) {
        if (cancelled && cancelled())
            throw std::runtime_error("分路处理已取消。");
        auto block = processor.render(4096);
        result.insert(result.end(), block.samples.begin(), block.samples.end());
        if (progress)
            progress(double(processor.position() - r.begin) / r.size());
    }
    auto processed = Document::from(d.rate, d.channels, std::move(result));
    auto output = d.replace(r, processed.pieces);
    output.markers = d.markers;
    output.keys = d.keys;
    return output;
}
} // namespace sk
