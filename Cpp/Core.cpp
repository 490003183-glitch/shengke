#include "Core.hpp"
#include "KeyAnalysis.hpp"
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unistd.h>

namespace sk {
static std::atomic<uint64_t> revision{1};
static constexpr double pi = 3.14159265358979323846;
Asset::Asset(int ch, std::vector<float> v) : channels(ch), data(std::move(v)) {
    if (ch < 1 || ch > 2 || data.size() % ch)
        throw std::runtime_error("支持单/双声道，样本长度必须一致。");
    for (float &x : data)
        if (!std::isfinite(x))
            x = 0;
    peaks.resize(size_t((frames() + 255) / 256) * channels);
    for (Frame i = 0; i < frames(); ++i)
        for (int c = 0; c < ch; ++c) {
            float x = sample(i, c);
            peaks[size_t(i / 256) * ch + c].add({x, x});
        }
}
Peak Asset::peak(Range r, int c) const {
    Peak p;
    Frame f = r.begin;
    while (f < r.end && f % 256) {
        float x = sample(f++, c);
        p.add({x, x});
    }
    while (f + 256 <= r.end) {
        p.add(peaks[size_t(f / 256) * channels + c]);
        f += 256;
    }
    while (f < r.end) {
        float x = sample(f++, c);
        p.add({x, x});
    }
    return p;
}
Document::Document() : revision(sk::revision++) {}
Document Document::from(double rate, int channels, std::vector<float> samples) {
    if (!std::isfinite(rate) || rate <= 0)
        throw std::runtime_error("采样率无效。");
    Document d;
    d.rate = rate;
    d.channels = channels;
    auto a = std::make_shared<Asset>(channels, std::move(samples));
    if (a->frames())
        d.pieces.push_back({a, 0, a->frames()});
    return d;
}
Frame Document::frames() const {
    Frame n = 0;
    for (auto &p : pieces)
        n += p.count;
    return n;
}
void Document::check(Range r) const {
    if (r.begin < 0 || r.end < r.begin || r.end > frames())
        throw std::runtime_error("选区超出音频范围。");
}
std::vector<Piece> Document::slice(Range r) const {
    check(r);
    std::vector<Piece> out;
    Frame at = 0;
    for (auto &p : pieces) {
        Frame a = std::max(at, r.begin), b = std::min(at + p.count, r.end);
        if (a < b)
            out.push_back({p.asset, p.offset + a - at, b - a});
        at += p.count;
        if (at >= r.end)
            break;
    }
    return out;
}
std::vector<float> Document::samples(Range r) const {
    auto parts = slice(r);
    std::vector<float> out;
    out.reserve(size_t(r.size()) * channels);
    for (auto &p : parts) {
        auto b = p.asset->data.begin() + p.offset * channels;
        out.insert(out.end(), b, b + p.count * channels);
    }
    return out;
}
Peak Document::peak(Range r, int c) const {
    Peak out;
    for (auto &p : slice(r))
        out.add(p.asset->peak({p.offset, p.offset + p.count}, c));
    return out;
}
// Conservative display envelope at overview scales; exact samples when zoomed in.
// Subdivide at nodes so a peak is never amplified with an unrelated section's gain.
Peak volumePeak(const Document &d, Range r, int c, const AutomationCurve &curve, Frame origin,
                double faderDB) {
    Peak out;
    if (r.empty())
        return out;
    double trim = branchGain(faderDB);
    if (r.size() <= 256) {
        auto data = d.samples(r);
        for (Frame f = r.begin; f < r.end; ++f) {
            float v = float(data[(f - r.begin) * d.channels + c] * trim *
                            curveGain(curve.at(f - origin)));
            out.add({v, v});
        }
        return out;
    }
    Frame begin = r.begin;
    auto append = [&](Frame end) {
        if (end <= begin)
            return;
        auto peak = d.peak({begin, end}, c);
        double gain = trim * std::max(curveGain(curve.at(begin - origin)),
                                      curveGain(curve.at(end - 1 - origin)));
        out.add({float(peak.low * gain), float(peak.high * gain)});
        begin = end;
    };
    for (const auto &p : curve.points)
        if (p.frame + origin > begin && p.frame + origin < r.end)
            append(p.frame + origin);
    append(r.end);
    return out;
}
Document Document::replace(Range r, std::vector<Piece> insert) const {
    check(r);
    Document out = *this;
    out.revision = sk::revision++;
    out.pieces = slice({0, r.begin});
    Frame added = 0;
    for (auto &p : insert)
        if (p.count > 0) {
            out.pieces.push_back(p);
            added += p.count;
        }
    auto tail = slice({r.end, frames()});
    out.pieces.insert(out.pieces.end(), tail.begin(), tail.end());
    out.keys = replaceKeyRange(keys, r, added);
    out.markers.clear();
    for (auto m : markers) {
        if (r.empty()) {
            if (m.frame >= r.begin)
                m.frame += added;
        } else if (m.frame >= r.end)
            m.frame += added - r.size();
        else if (m.frame > r.begin)
            continue;
        out.markers.push_back(m);
    }
    return out;
}
Document Document::crop(Range r) const {
    check(r);
    Document d = *this;
    d.revision = sk::revision++;
    d.pieces = slice(r);
    d.keys = cropKeyMap(keys, r);
    d.markers.clear();
    for (auto m : markers)
        if (m.frame >= r.begin && m.frame <= r.end) {
            m.frame -= r.begin;
            d.markers.push_back(m);
        }
    return d;
}
float gainMultiplier(Frame frame, Range range, double db, double rate, double fadeMS) {
    if (frame < range.begin || frame >= range.end)
        return 1;
    if (fadeMS == 0)
        return float(pow(10, db / 20));
    Frame edge = std::min(std::max<Frame>(1, llround(rate * fadeMS / 1000)),
                          std::max<Frame>(1, (range.size() - 1) / 2));
    double t = std::min(1., double(std::min(frame - range.begin, range.end - 1 - frame)) / edge);
    return float(1 + (pow(10, db / 20) - 1) * (.5 - .5 * cos(pi * t)));
}
Document gain(const Document &d, Range r, double db, double fadeMS) {
    d.check(r);
    if (r.empty() || !std::isfinite(db) || db < -60 || db > 24 || !std::isfinite(fadeMS) ||
        fadeMS < 0 || fadeMS > 5000)
        throw std::runtime_error("选区音量参数无效。");
    if (db == 0)
        return d;
    auto v = d.samples(r);
    for (Frame i = 0; i < r.size(); ++i) {
        float g = gainMultiplier(r.begin + i, r, db, d.rate, fadeMS);
        for (int c = 0; c < d.channels; ++c)
            v[size_t(i) * d.channels + c] *= g;
    }
    auto processed = Document::from(d.rate, d.channels, std::move(v));
    auto next = d.replace(r, processed.pieces);
    next.markers = d.markers;
    next.keys = d.keys;
    return next;
}
Document effect(const Document &d, Range r, Effect effect, double parameter) {
    d.check(r);
    if (r.empty())
        return d;
    if (!std::isfinite(parameter))
        throw std::runtime_error("处理参数无效。");
    auto v = d.samples(r);
    float multiplier = 1;
    if (effect == Effect::Gain) {
        if (parameter < -96 || parameter > 48)
            throw std::runtime_error("增益范围为 -96 至 48 dB。");
        multiplier = pow(10, parameter / 20);
    }
    if (effect == Effect::Normalize) {
        if (parameter < -96 || parameter > 0)
            throw std::runtime_error("归一化目标为 -96 至 0 dBFS。");
        float peak = 0;
        for (float x : v)
            peak = std::max(peak, std::abs(x));
        multiplier = peak ? pow(10, parameter / 20) / peak : 1;
    }
    for (Frame f = 0; f < r.size(); ++f)
        for (int c = 0; c < d.channels; ++c) {
            float &x = v[size_t(f) * d.channels + c];
            float t = r.size() > 1 ? float(f) / (r.size() - 1) : 1;
            switch (effect) {
            case Effect::Gain:
            case Effect::Normalize:
                x *= multiplier;
                break;
            case Effect::FadeIn:
                x *= t;
                break;
            case Effect::FadeOut:
                x *= 1 - t;
                break;
            case Effect::Silence:
                x = 0;
                break;
            case Effect::Invert:
                x = -x;
                break;
            case Effect::Reverse:
                if (f < r.size() / 2)
                    std::swap(x, v[size_t(r.size() - 1 - f) * d.channels + c]);
                break;
            }
        }
    auto processed = Document::from(d.rate, d.channels, std::move(v));
    auto next = d.replace(r, processed.pieces);
    next.markers = d.markers;
    if (effect != Effect::Reverse && effect != Effect::Silence)
        next.keys = d.keys;
    return next;
}
Deletion erase(const Document &d, Range r) {
    d.check(r);
    if (r.empty())
        return {d, r.begin, 0};
    Frame left = r.begin, right = d.frames() - r.end,
          fade = std::max<Frame>(1, llround(d.rate * .015));
    auto out = d.replace(r, {});
    out.markers.clear();
    Frame overlap = left && right ? std::min({fade, left, right}) : 0;
    for (auto m : d.markers) {
        if (m.frame >= r.begin && m.frame < r.end)
            continue;
        if (m.frame >= r.end)
            m.frame -= r.size() + overlap;
        out.markers.push_back(m);
    }
    std::stable_sort(out.markers.begin(), out.markers.end(),
                     [](auto &a, auto &b) { return a.frame < b.frame; });
    if (overlap) {
        auto a = d.samples({left - overlap, left}), b = d.samples({r.end, r.end + overlap});
        for (Frame f = 0; f < overlap; ++f) {
            float w = overlap > 1 ? float(.5 - .5 * cos(pi * double(f) / (overlap - 1))) : .5f;
            for (int c = 0; c < d.channels; ++c) {
                size_t i = size_t(f) * d.channels + c;
                a[i] = a[i] * (1 - w) + b[i] * w;
            }
        }
        auto middle = Document::from(d.rate, d.channels, std::move(a));
        out.pieces = d.slice({0, left - overlap});
        out.pieces.insert(out.pieces.end(), middle.pieces.begin(), middle.pieces.end());
        auto tail = d.slice({r.end + overlap, d.frames()});
        out.pieces.insert(out.pieces.end(), tail.begin(), tail.end());
    } else if (left == 0 && right) {
        Frame n = std::min(fade, right);
        auto v = out.samples({0, n});
        for (Frame f = 0; f < n; ++f) {
            float w = n > 1 ? float(.5 - .5 * cos(pi * double(f) / (n - 1))) : 0;
            for (int c = 0; c < d.channels; ++c)
                v[size_t(f) * d.channels + c] *= w;
        }
        auto middle = Document::from(d.rate, d.channels, std::move(v));
        auto markers = out.markers;
        out = out.replace({0, n}, middle.pieces);
        out.markers = markers;
    }
    out.keys = replaceKeyRange(d.keys, {r.begin - overlap, r.end}, 0);
    return {out, std::min(left - overlap, out.frames()), overlap};
}
Document silence(double rate, int ch, Frame n) {
    if (n < 1 || n > rate * 3600)
        throw std::runtime_error("静音长度至少一帧，最长 3600 秒。");
    return Document::from(rate, ch, std::vector<float>(size_t(n) * ch));
}
Document demo() {
    double rate = 48000;
    std::vector<float> v(48000 * 18 * 2);
    double notes[] = {220, 261.6256, 329.6276, 293.6648, 246.9417, 196};
    for (Frame i = 0; i < 48000 * 18; ++i) {
        double t = i / rate, f = notes[std::min(5, int(t / 3))],
               env = std::min(1., t / .08) * std::min(1., (18 - t) / 1.8),
               pulse = exp(-fmod(t, .5) * 8) * .5 + .2;
        for (int c = 0; c < 2; ++c)
            v[size_t(i) * 2 + c] =
                float((sin(2 * pi * f * t) + .34 * sin(2 * pi * f * 2 * t + c * .22)) * pulse *
                      env * .48);
    }
    auto d = Document::from(rate, 2, std::move(v));
    d.markers = {{0, "开始"}, {288000, "第二段"}, {576000, "尾段"}};
    return d;
}
void Editor::load(Document d) {
    state = {std::move(d), {0, 0}};
    saved = state.audio.revision;
    undo_.clear();
    redo_.clear();
    pendingDB = 0;
    scale = 1;
    fit();
}
void Editor::select(Range r) {
    flushGain();
    state.audio.check(r);
    state.selection = r;
}
void Editor::commit(Document d, Range r, std::string name) {
    d.check(r);
    undo_.push_back({state, std::move(name)});
    redo_.clear();
    // Key/marker-only edits keep an editable compensation curve. Audio edits bake it
    // into the result and start a fresh zero line, preventing double application.
    bool sameAudio = d.pieces.size() == state.audio.pieces.size() && d.rate == state.audio.rate &&
                     d.channels == state.audio.channels;
    for (size_t i = 0; sameAudio && i < d.pieces.size(); ++i) {
        const auto &a = d.pieces[i], &b = state.audio.pieces[i];
        sameAudio = a.asset == b.asset && a.offset == b.offset && a.count == b.count;
    }
    auto base = sameAudio ? state.volumeBase : nullptr;
    auto curve = sameAudio ? state.volume : AutomationCurve{};
    state = {std::move(d), r, std::move(base), std::move(curve)};
    clampView();
}
void Editor::undo() {
    if (pendingDB) {
        pendingDB = 0;
        return;
    }
    if (undo_.empty())
        return;
    redo_.push_back({state, undo_.back().name});
    state = undo_.back().state;
    undo_.pop_back();
    clampView();
}
void Editor::redo() {
    flushGain();
    if (redo_.empty())
        return;
    undo_.push_back({state, redo_.back().name});
    state = redo_.back().state;
    redo_.pop_back();
    clampView();
}
void Editor::flushGain() {
    if (pendingDB) {
        auto db = pendingDB;
        auto next = gain(state.audio, state.selection, db, gainFadeMS);
        pendingDB = 0;
        commit(next, state.selection, "选区音量与边界衔接");
    }
}
void Editor::adjustGain(double db) {
    if (!state.selection.empty())
        pendingDB = std::clamp(pendingDB + db, -60., 24.);
}
Document renderVolumeCurve(const State &state, const AutomationCurve &curve) {
    if (!state.audio.frames())
        return state.audio;
    Frame previous = -1;
    auto valid = [](double v) { return std::isfinite(v) && v >= branchSilenceDB && v <= 18; };
    if (!valid(curve.value))
        throw std::runtime_error("音量补偿超出范围。");
    for (const auto &p : curve.points) {
        if (p.frame <= previous || p.frame >= state.audio.frames() || !valid(p.value))
            throw std::runtime_error("音量补偿节点无效。");
        previous = p.frame;
    }
    auto base = state.volumeBase ? state.volumeBase : std::make_shared<const Document>(state.audio);
    // Retain unchanged pieces in undo history. Moving a local node must not
    // allocate another full-song audio buffer for every gesture.
    std::vector<Frame> boundaries{0, base->frames() - 1};
    for (const auto &p : state.volume.points)
        boundaries.push_back(p.frame);
    for (const auto &p : curve.points)
        boundaries.push_back(p.frame);
    std::sort(boundaries.begin(), boundaries.end());
    boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
    Range changed{base->frames(), 0};
    for (size_t i = 0; i < boundaries.size(); ++i) {
        Frame a = boundaries[i], b = i + 1 < boundaries.size() ? boundaries[i + 1] : a;
        if (state.volume.at(a) != curve.at(a) || state.volume.at(b) != curve.at(b)) {
            changed.begin = std::min(changed.begin, a);
            changed.end = std::max(changed.end, b + 1);
        }
    }
    auto next = state.audio;
    if (changed.end > changed.begin) {
        auto data = base->samples(changed);
        for (Frame f = changed.begin; f < changed.end; ++f) {
            double g = curveGain(curve.at(f));
            for (int c = 0; c < base->channels; ++c)
                data[(f - changed.begin) * base->channels + c] *= g;
        }
        auto clip = Document::from(base->rate, base->channels, std::move(data));
        next = state.audio.replace(changed, clip.pieces);
    } else {
        next.revision = sk::revision++;
    }
    next.markers = state.audio.markers;
    next.keys = state.audio.keys;
    return next;
}
void Editor::commitVolumeCurve(Document next, AutomationCurve curve) {
    auto base = state.volumeBase ? state.volumeBase : std::make_shared<const Document>(state.audio);
    commit(std::move(next), state.selection, "音量补偿线");
    state.volumeBase = std::move(base);
    state.volume = std::move(curve);
}
void Editor::setVolumeCurve(AutomationCurve curve) {
    flushGain();
    if (state.audio.frames()) {
        auto next = renderVolumeCurve(state, curve);
        commitVolumeCurve(std::move(next), std::move(curve));
    }
}
void Editor::copy() {
    flushGain();
    if (state.selection.empty())
        return;
    clipboard = state.audio.crop(state.selection);
    clipboard.markers.clear();
    hasClipboard = true;
}
void Editor::remove() {
    flushGain();
    if (state.selection.empty())
        return;
    auto result = erase(state.audio, state.selection);
    commit(result.audio, {result.cursor, result.cursor}, "删除");
}
void Editor::cut() {
    copy();
    remove();
}
void Editor::paste() {
    flushGain();
    if (!hasClipboard)
        return;
    if (clipboard.rate != state.audio.rate || clipboard.channels != state.audio.channels)
        throw std::runtime_error("粘贴需要相同采样率和声道数。");
    auto r = state.selection;
    commit(state.audio.replace(r, clipboard.pieces), {r.begin, r.begin + clipboard.frames()},
           "粘贴");
}
void Editor::crop() {
    flushGain();
    auto r = state.selection;
    if (r.empty())
        return;
    commit(state.audio.crop(r), {0, r.size()}, "裁剪");
    fit();
}
void Editor::apply(Effect e, double p) {
    flushGain();
    commit(effect(state.audio, effective(), e, p), state.selection, "音频处理");
}
void Editor::addSilence(double seconds) {
    flushGain();
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > 3600)
        throw std::runtime_error("静音长度无效。");
    auto r = state.selection;
    auto s = silence(state.audio.rate, state.audio.channels, llround(seconds * state.audio.rate));
    commit(state.audio.replace(r, s.pieces), {r.begin, r.begin + s.frames()}, "插入静音");
}
void Editor::fit() {
    viewStart = 0;
    viewLength = std::max<Frame>(1, state.audio.frames());
}
void Editor::clampView() {
    viewLength = std::clamp(viewLength, 1., double(std::max<Frame>(1, state.audio.frames())));
    viewStart = std::clamp(viewStart, 0., std::max(0., state.audio.frames() - viewLength));
}
void Editor::zoom(double factor, double anchor) {
    if (!std::isfinite(factor) || factor <= 0)
        return;
    double fraction = std::clamp((anchor - viewStart) / viewLength, 0., 1.);
    viewLength =
        std::clamp(viewLength / factor, 1., double(std::max<Frame>(1, state.audio.frames())));
    viewStart = anchor - fraction * viewLength;
    clampView();
}
void Editor::pan(double frames) {
    viewStart += frames;
    clampView();
}
std::string timeText(double seconds) {
    int64_t ms = std::max<int64_t>(0, llround(seconds * 1000));
    std::ostringstream s;
    s << std::setfill('0') << std::setw(2) << ms / 3600000 << ":" << std::setw(2) << ms / 60000 % 60
      << ":" << std::setw(2) << ms / 1000 % 60 << "." << std::setw(3) << ms % 1000;
    return s.str();
}
Frame parseTime(const std::string &text, double rate, bool samples) {
    std::istringstream ss(text);
    std::string part;
    double n = 0;
    int fields = 0;
    while (std::getline(ss, part, ':')) {
        size_t used = 0;
        double x = std::stod(part, &used);
        while (used < part.size() && isspace(part[used]))
            ++used;
        if (used != part.size() || x < 0 || !std::isfinite(x) || (fields && x >= 60) ||
            fields >= 3 || (samples && fields))
            throw std::runtime_error("时间格式无效。");
        n = n * 60 + x;
        ++fields;
    }
    if (!fields || !std::isfinite(n) || n > (double(INT64_MAX) / std::max(1., rate)))
        throw std::runtime_error("时间超出范围。");
    if (samples && floor(n) != n)
        throw std::runtime_error("样本位置必须为整数。");
    return llround(samples ? n : n * rate);
}
static std::string readText(const std::filesystem::path &p) {
    std::ifstream f(p, std::ios::binary);
    if (!f)
        throw std::runtime_error("无法读取文件：" + p.string());
    return {std::istreambuf_iterator<char>(f), {}};
}
std::string Notes::extract(const std::string &s) {
    std::string marker = "<!-- notes -->\n";
    auto at = s.find(marker);
    return s.rfind("<!-- WaveStudio usage-notes -->", 0) == 0 && at != std::string::npos
               ? s.substr(at + marker.size())
               : s;
}
Notes::Notes(std::filesystem::path p, std::string v) : path(std::move(p)), version(std::move(v)) {
    if (std::filesystem::exists(path))
        body = extract(readText(path));
    save(body);
}
void Notes::save(const std::string &s) {
    std::filesystem::create_directories(path.parent_path());
    auto temp = path;
    temp += ".new-" + std::to_string(getpid());
    try {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        f << "<!-- WaveStudio usage-notes -->\n# 声刻使用建议\n\n当前版本：" << version
          << "\n\n<!-- notes -->\n"
          << s;
        f.close();
        if (!f)
            throw std::runtime_error("使用建议保存失败。");
        std::filesystem::rename(temp, path);
        body = s;
    } catch (...) {
        std::filesystem::remove(temp);
        throw;
    }
}
void Notes::importFile(const std::filesystem::path &p) {
    auto ext = p.extension().string();
    if (ext != ".md" && ext != ".markdown")
        throw std::runtime_error("请导入 Markdown 文件。");
    if (std::filesystem::file_size(p) > 2000000)
        throw std::runtime_error("使用建议文件超过 2 MB。");
    auto incoming = extract(readText(p));
    save(body.empty() ? incoming : body + "\n\n" + incoming);
}
} // namespace sk
