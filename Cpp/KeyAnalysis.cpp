#include "KeyAnalysis.hpp"
#include "PitchShift.hpp"
#include "dsp/keydetection/GetKeyMode.h"
#include <array>
#include <cctype>
#include <limits>

namespace sk {
static std::atomic<uint64_t> nextKeyID{1};
static const char *majorNames[] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
static const char *minorNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "Bb", "B"};
static void identify(KeyMap &map) {
    for (auto &r : map.regions)
        if (!r.id)
            r.id = nextKeyID++;
}
std::string keyName(MusicalKey key) {
    return key.known() ? std::string((key.minor ? minorNames : majorNames)[key.tonic]) +
                             (key.minor ? " minor" : " major")
                       : "未确定 Key";
}
std::string numberedKey(MusicalKey key) {
    if (!key.known())
        return "1=?";
    // Keep the full mode for correction/transposition; a minor tonic is not the notation's "1".
    return std::string("1=") + majorNames[(key.tonic + (key.minor ? 3 : 0)) % 12];
}
MusicalKey parseKey(const std::string &text) {
    std::string s;
    for (unsigned char ch : text)
        if (!std::isspace(ch))
            s += char(std::tolower(ch));
    if (s.empty() || s[0] < 'a' || s[0] > 'g')
        throw std::runtime_error("请输入完整 Key，例如 C major 或 A minor。");
    int tonic = std::array<int, 7>{9, 11, 0, 2, 4, 5, 7}[s[0] - 'a'];
    size_t n = 1;
    if (n < s.size() && (s[n] == '#' || s[n] == 'b')) {
        tonic += s[n] == '#' ? 1 : -1;
        ++n;
    }
    auto mode = s.substr(n);
    if (mode != "major" && mode != "minor" && mode != "maj" && mode != "min" && mode != "m")
        throw std::runtime_error("请明确选择 major（大调）或 minor（小调）。");
    return {(tonic + 12) % 12, mode == "minor" || mode == "min" || mode == "m"};
}
int keyShift(MusicalKey source, MusicalKey target) {
    if (!source.known() || !target.known())
        throw std::runtime_error("请先确定原 Key 和目标 Key。");
    if (source.minor != target.minor)
        throw std::runtime_error(
            "升降半音保留大小调性质，不能把大调直接变成小调；请选择同调式目标。");
    int n = (target.tonic - source.tonic + 12) % 12;
    return n > 6 ? n - 12 : n;
}
void validateKeyParameters(KeyParameters p) {
    if (!std::isfinite(p.windowSeconds) || p.windowSeconds < 1 || p.windowSeconds > 60 ||
        !std::isfinite(p.minimumSeconds) || p.minimumSeconds < .5 || p.minimumSeconds > 120)
        throw std::runtime_error("分析窗口为 1–60 秒，最短调性段为 0.5–120 秒。");
}
static void compact(KeyMap &map) {
    std::vector<KeyRegion> out;
    for (auto r : map.regions) {
        if (r.range.empty())
            continue;
        if (!out.empty() && !r.confirmed && !out.back().confirmed && r.key == out.back().key &&
            out.back().range.end == r.range.begin) {
            auto &prev = out.back();
            prev.confidence =
                (prev.confidence * prev.range.size() + r.confidence * r.range.size()) /
                (prev.range.size() + r.range.size());
            prev.range.end = r.range.end;
        } else
            out.push_back(r);
    }
    map.regions = std::move(out);
    identify(map);
}
KeyMap analyseKeys(const Document &d, KeyParameters parameters,
                   const std::function<void(double)> &progress,
                   const std::function<bool()> &cancelled) {
    validateKeyParameters(parameters);
    if (!d.frames())
        throw std::runtime_error("请先打开音频。");
    GetKeyMode::Config config(d.rate, 440);
    // QM's Config uses seconds (despite the historic Vamp UI's 'chroma frames' wording).
    config.hpcpAverage = parameters.windowSeconds;
    config.medianAverage =
        .001; // One frame: our explicit minimum-duration stage handles segmentation.
    config.frameOverlapFactor = 1;
    config.decimationFactor = d.rate >= 40000 ? 8 : d.rate >= 20000 ? 4 : d.rate >= 10000 ? 2 : 1;
    GetKeyMode detector(config);
    const Frame block = detector.getBlockSize(), hop = detector.getHopSize();
    const Frame history = std::max<Frame>(1, std::ceil(parameters.windowSeconds * d.rate / block));
    std::vector<double> input(size_t(block), 0);
    struct Point {
        Frame at;
        MusicalKey key;
        double confidence;
    };
    std::vector<Point> points;
    Frame index = 0;
    for (Frame at = 0; at < d.frames(); at += hop, ++index) {
        if (cancelled && cancelled())
            throw std::runtime_error("识别已取消。");
        auto samples = d.samples({at, std::min(d.frames(), at + block)});
        Frame count = samples.size() / d.channels;
        double left = 0, right = 0, mixEnergy = 0;
        for (Frame f = 0; f < count; ++f) {
            double l = samples[size_t(f) * d.channels],
                   r = d.channels == 2 ? samples[size_t(f) * 2 + 1] : l;
            left += l * l;
            right += r * r;
            mixEnergy += (l + r) * (l + r) * .25;
        }
        bool cancellation = mixEnergy < .1 * std::max(left, right);
        std::fill(input.begin(), input.end(), 0.);
        for (Frame f = 0; f < count; ++f) {
            double l = samples[size_t(f) * d.channels],
                   r = d.channels == 2 ? samples[size_t(f) * 2 + 1] : l;
            input[size_t(f)] = cancellation ? (left >= right ? l : r) : (l + r) * .5;
        }
        int detected = detector.process(input.data());
        auto strengths = detector.getKeyStrengths();
        double best = -1, second = -1;
        for (int k = 0; k < 24; ++k)
            if (std::isfinite(strengths[k])) {
                if (strengths[k] > best) {
                    second = best;
                    best = strengths[k];
                } else
                    second = std::max(second, strengths[k]);
            }
        double confidence =
            std::clamp((best - second) / .15, 0., 1.) * std::clamp((best + .1) / .8, 0., 1.);
        bool silent = std::max(left, right) / std::max<Frame>(1, count) < 1e-7;
        MusicalKey key = (!silent && detected >= 1 && detected <= 24)
                             ? MusicalKey{(detected - 1) % 12, detected > 12}
                             : MusicalKey{};
        if (silent)
            confidence = 0;
        // Place each trailing-window estimate at its centre, compensating its analysis lag.
        Frame centre = std::clamp<Frame>(at + block / 2 - std::min(index, history - 1) * hop / 2, 0,
                                         d.frames() - 1);
        points.push_back({centre, key, confidence});
        if (progress)
            progress(double(std::min(d.frames(), at + hop)) / d.frames());
    }
    KeyMap result;
    result.parameters = parameters;
    result.analysed = true;
    for (size_t i = 0; i < points.size(); ++i) {
        Frame start = i ? (points[i - 1].at + points[i].at) / 2 : 0;
        Frame end = i + 1 < points.size() ? (points[i].at + points[i + 1].at) / 2 : d.frames();
        result.regions.push_back({{start, end}, points[i].key, points[i].confidence, false, 0});
    }
    compact(result);
    Frame minimum = llround(parameters.minimumSeconds * d.rate);
    while (result.regions.size() > 1) {
        auto it =
            std::min_element(result.regions.begin(), result.regions.end(),
                             [](auto &a, auto &b) { return a.range.size() < b.range.size(); });
        if (it->range.size() >= minimum)
            break;
        size_t i = it - result.regions.begin();
        size_t neighbour =
            i == 0 ? 1
            : i + 1 == result.regions.size()
                ? i - 1
                : (result.regions[i - 1].range.size() >= result.regions[i + 1].range.size()
                       ? i - 1
                       : i + 1);
        auto &n = result.regions[neighbour];
        n.confidence = n.confidence * n.range.size() / (n.range.size() + it->range.size());
        n.range = {std::min(n.range.begin, it->range.begin), std::max(n.range.end, it->range.end)};
        result.regions.erase(result.regions.begin() + i);
        compact(result);
    }
    if (d.seconds() < parameters.windowSeconds)
        for (auto &r : result.regions)
            r.confidence = std::min(r.confidence, .25);
    return result;
}
KeyMap preserveConfirmed(KeyMap automatic, const KeyMap &current, Frame frames) {
    for (auto fixed : current.regions)
        if (fixed.confirmed) {
            fixed.range.begin = std::clamp<Frame>(fixed.range.begin, 0, frames);
            fixed.range.end = std::clamp<Frame>(fixed.range.end, fixed.range.begin, frames);
            if (fixed.range.empty())
                continue;
            std::vector<KeyRegion> next;
            for (auto a : automatic.regions) {
                if (a.range.end <= fixed.range.begin || a.range.begin >= fixed.range.end)
                    next.push_back(a);
                else {
                    if (a.range.begin < fixed.range.begin) {
                        auto l = a;
                        l.range.end = fixed.range.begin;
                        l.id = 0;
                        next.push_back(l);
                    }
                    if (a.range.end > fixed.range.end) {
                        auto r = a;
                        r.range.begin = fixed.range.end;
                        r.id = 0;
                        next.push_back(r);
                    }
                }
            }
            next.push_back(fixed);
            std::sort(next.begin(), next.end(),
                      [](auto &a, auto &b) { return a.range.begin < b.range.begin; });
            automatic.regions = std::move(next);
        }
    compact(automatic);
    return automatic;
}
KeyMap replaceKeyRange(const KeyMap &map, Range removed, Frame inserted) {
    KeyMap out = map;
    out.regions.clear();
    out.stale = map.analysed;
    Frame delta = inserted - removed.size();
    for (auto r : map.regions) {
        if (r.range.end <= removed.begin)
            out.regions.push_back(r);
        else if (r.range.begin >= removed.end) {
            r.range.begin += delta;
            r.range.end += delta;
            out.regions.push_back(r);
        } else {
            if (r.range.begin < removed.begin) {
                auto l = r;
                l.range.end = removed.begin;
                l.id = 0;
                out.regions.push_back(l);
            }
            if (r.range.end > removed.end) {
                r.range.begin = removed.end + delta;
                r.range.end += delta;
                r.id = 0;
                out.regions.push_back(r);
            }
        }
    }
    if (inserted && map.analysed)
        out.regions.push_back({{removed.begin, removed.begin + inserted}, {}, 0, false, 0});
    std::sort(out.regions.begin(), out.regions.end(),
              [](auto &a, auto &b) { return a.range.begin < b.range.begin; });
    compact(out);
    return out;
}
KeyMap cropKeyMap(const KeyMap &map, Range crop) {
    KeyMap out = map;
    out.regions.clear();
    for (auto r : map.regions) {
        r.range = {std::max(r.range.begin, crop.begin) - crop.begin,
                   std::min(r.range.end, crop.end) - crop.begin};
        if (r.range.end > r.range.begin)
            out.regions.push_back(r);
    }
    return out;
}
void confirmKeyRegion(Document &d, uint64_t id, MusicalKey key, Range range) {
    d.check(range);
    if (range.empty() || !key.known())
        throw std::runtime_error("请指定非空区间和完整 Key。");
    auto it = std::find_if(d.keys.regions.begin(), d.keys.regions.end(),
                           [id](auto &r) { return r.id == id; });
    if (it == d.keys.regions.end())
        throw std::runtime_error("该调性区间已变化，请重新选择。");
    KeyMap fixed;
    fixed.regions.push_back({range, key, 1, true, it->id});
    it->confirmed = false; // Moving one's own boundaries may release previously confirmed space.
    d.keys = preserveConfirmed(d.keys, fixed, d.frames());
}
bool moveSharedKeyBoundary(Document &d, uint64_t leftID, Frame frame) {
    auto &regions = d.keys.regions;
    for (size_t i = 0; i + 1 < regions.size(); ++i) {
        auto &left = regions[i];
        auto &right = regions[i + 1];
        if (left.id != leftID || left.range.end != right.range.begin)
            continue;
        frame = std::clamp(frame, left.range.begin + 1, right.range.end - 1);
        if (frame == left.range.end)
            return false;
        left.range.end = right.range.begin = frame;
        // Preserve the explicitly adjusted boundary through subsequent analyses.
        left.confirmed = right.confirmed = true;
        return true;
    }
    return false;
}
MusicalKey dominantKey(const KeyMap &map, Range r) {
    std::array<Frame, 24> lengths{};
    for (auto &s : map.regions)
        if (s.key.known())
            lengths[s.key.tonic + (s.key.minor ? 12 : 0)] +=
                std::max<Frame>(0, std::min(r.end, s.range.end) - std::max(r.begin, s.range.begin));
    auto it = std::max_element(lengths.begin(), lengths.end());
    return *it > 0 ? MusicalKey{int(it - lengths.begin()) % 12, it - lengths.begin() >= 12}
                   : MusicalKey{};
}
std::vector<PitchOperation> uniformKeyPlan(Range r, MusicalKey source, MusicalKey target) {
    return {{r, double(keyShift(source, target))}};
}
std::vector<PitchOperation> normalizeKeyPlan(const Document &d, Range range, MusicalKey target) {
    d.check(range);
    std::vector<PitchOperation> plan;
    Frame covered = range.begin;
    for (auto &r : d.keys.regions) {
        Range piece{std::max(range.begin, r.range.begin), std::min(range.end, r.range.end)};
        if (piece.end <= piece.begin)
            continue;
        if (piece.begin != covered || !r.confirmed || !r.key.known())
            throw std::runtime_error(
                "请先确认处理范围内每个调性区间，未确定区间不能自动统一转调。");
        plan.push_back({piece, double(keyShift(r.key, target))});
        covered = piece.end;
    }
    if (covered != range.end || plan.empty())
        throw std::runtime_error("调性区间未完整覆盖处理范围，请先识别并确认。");
    return plan;
}
static KeyMap shiftedKeys(const KeyMap &source, const std::vector<PitchOperation> &plan) {
    KeyMap map = source;
    for (auto &op : plan) {
        if (op.semitones == 0)
            continue;
        std::vector<KeyRegion> next;
        for (auto r : map.regions) {
            Range overlap{std::max(r.range.begin, op.range.begin),
                          std::min(r.range.end, op.range.end)};
            if (overlap.end <= overlap.begin) {
                next.push_back(r);
                continue;
            }
            if (r.range.begin < overlap.begin) {
                auto l = r;
                l.range.end = overlap.begin;
                l.id = 0;
                next.push_back(l);
            }
            auto middle = r;
            middle.range = overlap;
            middle.id = 0;
            if (std::abs(op.semitones - std::round(op.semitones)) < 1e-8 && middle.key.known())
                middle.key.tonic =
                    (middle.key.tonic + int(std::round(op.semitones)) % 12 + 12) % 12;
            else {
                middle.key = {};
                middle.confirmed = false;
                middle.confidence = 0;
                map.stale = true;
            }
            next.push_back(middle);
            if (r.range.end > overlap.end) {
                r.range.begin = overlap.end;
                r.id = 0;
                next.push_back(r);
            }
        }
        map.regions = std::move(next);
    }
    compact(map);
    return map;
}
Document transposePlan(const Document &d, const std::vector<PitchOperation> &plan,
                       const std::function<bool()> &cancelled, Frame previewEnd) {
    Document result = d;
    Frame previous = -1;
    for (auto op : plan) {
        d.check(op.range);
        if (op.range.begin < previous || op.range.empty() || !std::isfinite(op.semitones) ||
            std::abs(op.semitones) > 24)
            throw std::runtime_error("转调区间或半音参数无效。");
        previous = op.range.end;
        if (previewEnd >= 0)
            op.range.end = std::min(op.range.end, previewEnd);
        if (op.range.end <= op.range.begin || op.semitones == 0)
            continue;
        if (cancelled && cancelled())
            throw std::runtime_error("转调已取消。");
        auto shifted = transpose(d, op.range, op.semitones, cancelled);
        result = result.replace(op.range, shifted.slice(op.range));
    }
    result.markers = d.markers;
    result.keys = shiftedKeys(d.keys, plan);
    return result;
}
} // namespace sk
