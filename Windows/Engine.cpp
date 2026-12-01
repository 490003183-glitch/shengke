#include "../Cpp/Core.hpp"
#include "../Cpp/KeyAnalysis.hpp"
#include "../Cpp/PitchShift.hpp"
#include "../Cpp/PluginHost.hpp"
#include "../ThirdParty/nlohmann/json.hpp"
#include "Decode.hpp"
#include <cstring>
#include <fstream>

using namespace sk;
using Json = nlohmann::json;
namespace fs = std::filesystem;
namespace {
Editor editor;
std::atomic<bool> interrupted{false};
std::atomic<int> progress{0};
bool cancelled() {
    return interrupted.load();
}
void report(double fraction) {
    progress = int(fraction * 100);
}
fs::path path(const Json &j) {
    return fs::u8path(j.get<std::string>());
}
std::vector<float> readPCM(const fs::path &p, int channels) {
    auto size = fs::file_size(p);
    if (channels < 1 || channels > 2 || size % (4 * channels) || size > 2147483648ull)
        throw std::runtime_error("音频声道或数据长度超出支持范围。");
    std::vector<float> data(size / 4);
    std::ifstream input(p, std::ios::binary);
    if (!input.read(reinterpret_cast<char *>(data.data()), size))
        throw std::runtime_error("读取音频失败。");
    return data;
}
void writePCM(const fs::path &p, const std::vector<float> &data) {
    std::ofstream output(p, std::ios::binary);
    output.write(reinterpret_cast<const char *>(data.data()), data.size() * sizeof(float));
    output.close();
    if (!output)
        throw std::runtime_error("写入音频失败，请检查磁盘空间。");
}
Range range(const Json &j) {
    return {j.at("a"), j.at("b")};
}
Json state() {
    auto &d = editor.state.audio;
    Json keys = Json::array(), marks = Json::array();
    for (const auto &k : d.keys.regions)
        keys.push_back({{"id", k.id},
                        {"a", k.range.begin},
                        {"b", k.range.end},
                        {"name", keyName(k.key)},
                        {"label", numberedKey(k.key)},
                        {"tonic", k.key.tonic},
                        {"minor", k.key.minor},
                        {"confirmed", k.confirmed},
                        {"confidence", k.confidence},
                        {"target", k.target ? keyTargetText(*k.target) : ""}});
    for (const auto &m : d.markers)
        marks.push_back({{"frame", m.frame}, {"name", m.name}});
    return {{"rev", d.revision},
            {"frames", d.frames()},
            {"rate", d.rate},
            {"ch", d.channels},
            {"a", editor.state.selection.begin},
            {"b", editor.state.selection.end},
            {"start", editor.viewStart},
            {"span", editor.viewLength},
            {"pendingDB", editor.pendingDB},
            {"dirty", editor.dirty()},
            {"undo", editor.canUndo()},
            {"redo", editor.canRedo()},
            {"clipboard", editor.hasClipboard},
            {"keys", keys},
            {"analysed", d.keys.analysed},
            {"markers", marks},
            {"window", d.keys.parameters.windowSeconds},
            {"minimum", d.keys.parameters.minimumSeconds}};
}
AutomationCurve curve(const Json &j) {
    AutomationCurve c;
    c.value = j.at("value");
    for (const auto &p : j.at("points"))
        c.put(p.at("frame"), p.at("value"));
    return c;
}
HostedEffect effectSpec(const Json &j) {
    HostedEffect e;
    e.format = "VST3";
    e.path = j.at("path");
    e.name = j.value("name", fs::u8path(e.path).stem().u8string());
    e.identifier = j.value("id", std::string());
    e.bypass = j.value("bypass", false);
    for (const auto &p : j.value("parameters", Json::array())) {
        EffectParameter param;
        param.id = p.at("id");
        param.minimum = p.at("min");
        param.maximum = p.at("max");
        param.discrete = p.at("discrete");
        param.automatable = p.at("auto");
        param.curve = curve(p);
        e.parameters.push_back(param);
    }
    return e;
}
Json worker(const std::string &cmd, const Json &j) {
    if (cmd == "decode") {
        auto file = path(j.at("path"));
        if (!needsImportWorker(file))
            return {{"path", file.u8string()}, {"wrapper", ""}};
        auto result = decodeMusicFile(file, path(j.at("dir")), report);
        Json info = {{"path", result.path.u8string()}, {"wrapper", result.wrapper}};
        if (isOggFile(result.path)) {
            auto doc = readVorbis(result.path, report, 2147483648ull);
            auto raw = path(j.at("dir")) / "vorbis.f32";
            writePCM(raw, doc.samples({0, doc.frames()}));
            info["raw"] = raw.u8string();
        }
        return info;
    }
    if (cmd == "inspect") {
        auto fx = effectSpec(j);
        Json list = Json::array();
        for (auto &e : inspectHostedEffects(fx, j.at("rate"), j.at("ch"))) {
            Json params = Json::array();
            for (auto &p : e.parameters)
                params.push_back({{"id", p.id},
                                  {"name", p.name},
                                  {"unit", p.unit},
                                  {"min", p.minimum},
                                  {"max", p.maximum},
                                  {"value", p.curve.value},
                                  {"discrete", p.discrete},
                                  {"auto", p.automatable},
                                  {"points", Json::array()}});
            list.push_back({{"path", e.path},
                            {"id", e.identifier},
                            {"name", e.name},
                            {"bypass", false},
                            {"parameters", params}});
        }
        return list;
    }
    BranchGraph graph;
    for (int i = 0; i < 3; i++) {
        auto &t = graph.tracks[i];
        const auto &s = j.at("tracks").at(i);
        t.gain = curve(s);
        t.mute = s.at("mute");
        t.solo = s.at("solo");
        for (auto &fx : s.at("effects"))
            t.effects.push_back(effectSpec(fx));
    }
    auto data = readPCM(path(j.at("input")), j.at("ch"));
    writePCM(path(j.at("output")), renderBranches(data, j.at("rate"), j.at("ch"), graph,
                                                  createHostedProcessor, report, cancelled));
    return true;
}
std::vector<PitchOperation> pitchPlan(const Document &d, const Json &j, Range r) {
    std::string mode = j.value("mode", std::string("pending"));
    if (mode == "direct")
        return {{r, j.at("steps")}};
    if (mode == "uniform")
        return uniformKeyPlan(r, parseKey(j.at("source")), parseKey(j.at("target")));
    if (mode == "normalize")
        return normalizeKeyPlan(d, r, parseKey(j.at("target")));
    return pendingKeyPlan(d);
}
std::unique_ptr<PitchStream> stream;
Document analysisInput, guessInput;
std::atomic<bool> guessCancelled{false};
std::atomic<int> guessPercent{0};
KeyMap analysisResult;
Json analysisKeys;
std::atomic<bool> analysisCancelled{false};
std::atomic<int> analysisPercent{0};
Json command(const Json &j) {
    std::string cmd = j.at("cmd");
    auto &d = editor.state.audio;
    if (cmd == "decode" || cmd == "inspect" || cmd == "mix")
        return worker(cmd, j);
    if (cmd == "state")
        return state();
    if (cmd == "guessBegin") {
        guessInput = d.crop(range(j));
        guessCancelled = false;
        guessPercent = 0;
        return true;
    }
    if (cmd == "guessRun") {
        Document clip = std::move(guessInput);
        auto keys = analyseKeys(
            clip, {}, [](double n) { guessPercent = int(n * 100); },
            [] { return guessCancelled.load(); });
        return keyName(dominantKey(keys, {0, clip.frames()}));
    }
    if (cmd == "guessStop") {
        guessCancelled = true;
        return true;
    }
    if (cmd == "guessProgress")
        return guessPercent.load();
    if (cmd == "clampBoundary")
        return clampKeyBoundary(d, j.at("id"), j.at("frame"), j.at("right"));
    if (cmd == "keyDraft") {
        for (auto &r : d.keys.regions) {
            if (r.id != j.at("id").get<uint64_t>())
                continue;
            std::string name = j.at("name");
            if (name != numberedKey(r.key) && name != keyName(r.key)) {
                MusicalKey key =
                    name.find('=') == std::string::npos
                        ? parseKey(name)
                        : MusicalKey{(parseKeyTarget(name).numberedTonic + (r.key.minor ? 9 : 0)) %
                                         12,
                                     r.key.minor};
                if (!(key == r.key))
                    throw std::runtime_error("请先确认当前 Key 的修正。");
            }
            auto target = parseKeyTarget(j.at("target"));
            double offset = targetShift(r.key, target);
            auto destination = keyTargetText(target);
            if (r.key.known() && std::abs(offset - std::round(offset)) < 1e-9)
                destination = numberedKey(
                    {(r.key.tonic + (r.key.minor ? 3 : 0) + int(std::round(offset)) + 48) % 12,
                     false});
            return {{"steps", offset}, {"destination", destination}};
        }
        throw std::runtime_error("请重新选择区间。");
    }
    if (cmd == "dominant")
        return keyName(dominantKey(d.keys, range(j)));
    if (cmd == "pitchInfo") {
        auto r = range(j);
        d.check(r);
        auto info = Json::array();
        for (auto &op : allowedPitchPlan(d, pitchPlan(d, j, r)))
            info.push_back({{"a", op.range.begin}, {"b", op.range.end}, {"steps", op.semitones}});
        return info;
    }
    if (cmd == "analysisBegin") {
        analysisInput = d;
        analysisKeys = state().at("keys");
        analysisCancelled = false;
        analysisPercent = 0;
        return true;
    }
    if (cmd == "analysisRun") {
        auto automatic = analyseKeys(
            analysisInput, {j.at("window"), j.at("minimum")},
            [](double n) { analysisPercent = int(n * 100); },
            [] { return analysisCancelled.load(); });
        analysisResult = preserveConfirmed(automatic, analysisInput.keys, analysisInput.frames());
        return true;
    }
    if (cmd == "analysisFinish") {
        bool current = !analysisCancelled && d.revision == analysisInput.revision &&
                       state().at("keys") == analysisKeys;
        if (current) {
            auto next = d;
            next.keys = std::move(analysisResult);
            editor.commit(next, editor.state.selection, "调性识别");
        }
        analysisInput = Document();
        analysisResult = {};
        return current;
    }
    if (cmd == "analysisStop") {
        analysisCancelled = true;
        return true;
    }
    if (cmd == "analysisProgress")
        return analysisPercent.load();
    if (cmd == "load" || cmd == "record" || cmd == "branch") {
        int ch = j.at("ch");
        double rate = j.at("rate");
        auto samples = readPCM(path(j.at("path")), ch);
        if (cmd == "branch") {
            auto r = editor.effective();
            if (samples.size() != size_t(r.size()) * ch)
                throw std::runtime_error("分路结果长度错误。");
            auto original = d.samples(r);
            if (samples == original)
                return state();
            auto fade = std::min<Frame>(std::llround(rate * .015), r.size() / 2);
            for (Frame n = 0; n < fade; n++)
                for (int c = 0; c < ch; c++) {
                    float alpha =
                        fade > 1 ? float(.5 - .5 * std::cos(3.141592653589793 * n / (fade - 1)))
                                 : 0;
                    for (auto idx :
                         {r.begin > 0 ? n : -1, r.end < d.frames() ? r.size() - 1 - n : -1})
                        if (idx >= 0) {
                            auto k = size_t(idx) * ch + c;
                            samples[k] = original[k] * (1 - alpha) + samples[k] * alpha;
                        }
                }
        }
        auto audio = Document::from(rate, ch, std::move(samples));
        if (cmd == "load")
            editor.load(std::move(audio));
        else {
            auto r = cmd == "branch" ? editor.effective() : editor.state.selection;
            if (!d.frames())
                editor.commit(audio, {0, audio.frames()}, cmd);
            else {
                if (d.channels != ch || d.rate != rate)
                    throw std::runtime_error("录音格式不匹配。");
                editor.commit(d.replace(r, audio.pieces), {r.begin, r.begin + audio.frames()}, cmd);
            }
        }
    } else if (cmd == "new")
        editor.load(Document());
    else if (cmd == "demo")
        editor.load(demo());
    else if (cmd == "saved")
        editor.saved = d.revision;
    else if (cmd == "select")
        editor.select(range(j));
    else if (cmd == "fit")
        editor.fit();
    else if (cmd == "zoom")
        editor.zoom(j.at("factor"), j.at("at"));
    else if (cmd == "pan")
        editor.pan(j.at("delta"));
    else if (cmd == "view") {
        editor.viewStart = j.at("start");
        editor.viewLength = j.at("span");
        editor.clampView();
    } else if (cmd == "copy")
        editor.copy();
    else if (cmd == "cut")
        editor.cut();
    else if (cmd == "paste")
        editor.paste();
    else if (cmd == "remove")
        editor.remove();
    else if (cmd == "crop")
        editor.crop();
    else if (cmd == "undo")
        editor.undo();
    else if (cmd == "redo")
        editor.redo();
    else if (cmd == "silence")
        editor.addSilence(j.at("seconds"));
    else if (cmd == "effect")
        editor.apply(static_cast<Effect>(j.at("kind").get<int>()), j.value("value", 0.));
    else if (cmd == "adjustGain") {
        editor.gainFadeMS = j.at("fade");
        editor.adjustGain(j.at("delta"));
    } else if (cmd == "flush")
        editor.flushGain();
    else if (cmd == "gain")
        editor.commit(gain(d, editor.effective(), j.at("db"), j.at("fade")), editor.state.selection,
                      "增益");
    else if (cmd == "marker") {
        auto result = d;
        int index = j.value("index", -1);
        if (index < 0) {
            Frame frame =
                std::clamp(j.value("frame", editor.state.selection.begin), Frame(0), d.frames());
            result.markers.push_back({frame, j.at("name")});
            std::stable_sort(result.markers.begin(), result.markers.end(),
                             [](auto &a, auto &b) { return a.frame < b.frame; });
        } else if (j.contains("name"))
            result.markers.at(index).name = j.at("name");
        else
            result.markers.erase(result.markers.begin() + index);
        editor.commit(result, editor.state.selection, "标记");
    } else if (cmd == "export") {
        Range r = j.contains("a") ? range(j) : Range{0, d.frames()};
        std::ofstream output(path(j.at("path")), std::ios::binary);
        d.check(r);
        for (Frame at = r.begin; at < r.end; at += 65536) {
            auto chunk = d.samples({at, std::min(r.end, at + 65536)});
            output.write(reinterpret_cast<const char *>(chunk.data()), chunk.size() * 4);
        }
        output.close();
        if (!output)
            throw std::runtime_error("音频写入失败。");
    } else if (cmd == "analyse" || cmd == "guess") {
        KeyParameters kp{j.value("window", 15.), j.value("minimum", 15.)};
        if (cmd == "guess") {
            auto clip = d.crop(range(j));
            auto keys = analyseKeys(clip, kp, report, cancelled);
            return keyName(dominantKey(keys, {0, clip.frames()}));
        }
        auto keys = analyseKeys(d, kp, report, cancelled);
        auto result = d;
        result.keys = preserveConfirmed(keys, d.keys, d.frames());
        editor.commit(result, editor.state.selection, "调性识别");
    } else if (cmd == "key") {
        auto result = d;
        std::string action = j.at("action");
        auto id = j.value("id", uint64_t(0));
        if (action == "create" || action == "confirm") {
            std::string name = j.at("name");
            auto region = std::find_if(result.keys.regions.begin(), result.keys.regions.end(),
                                       [id](auto &r) { return r.id == id; });
            bool minor =
                action == "confirm" && region != result.keys.regions.end() && region->key.minor;
            MusicalKey key =
                name.find('=') == std::string::npos
                    ? parseKey(name)
                    : MusicalKey{(parseKeyTarget(name).numberedTonic + (minor ? 9 : 0)) % 12,
                                 minor};
            if (action == "create")
                createKeyRegion(result, key, range(j));
            else
                confirmKeyRegion(result, id, key, range(j));
        } else if (action == "target")
            setKeyTarget(result, id, parseKeyTarget(j.at("target")));
        else if (action == "delete")
            deleteKeyRegion(result, id);
        else if (action == "boundary") {
            if (!moveKeyBoundary(result, id, j.at("frame"), j.at("right")))
                return state();
            for (auto &region : result.keys.regions)
                if (region.id == id) {
                    auto selection = region.range;
                    editor.commit(std::move(result), selection, "调整调性边界");
                    return state();
                }
        }
        editor.commit(result, editor.state.selection, "调性区间");
    } else if (cmd == "transpose" || cmd == "stream") {
        auto r = j.contains("a") ? range(j) : editor.effective();
        d.check(r);
        auto plan = pitchPlan(d, j, r);
        if (cmd == "stream") {
            Document preview = d;
            if (j.contains("normalize"))
                preview = effect(d, r, Effect::Normalize, j.at("normalize"));
            stream = std::make_unique<PitchStream>(preview, allowedPitchPlan(d, plan),
                                                   editor.state.selection, editor.pendingDB,
                                                   editor.gainFadeMS);

        } else if (j.value("mode", std::string("pending")) == "pending" ||
                   std::any_of(plan.begin(), plan.end(),
                               [](auto &op) { return op.semitones != 0; }))
            editor.commit(transposePlan(d, plan, cancelled), editor.state.selection, "移调");
    } else
        throw std::runtime_error("未知编辑命令。");
    return state();
}
} // namespace
extern "C" __declspec(dllexport) const char *sk_command(const char *request) {
    thread_local std::string response;
    try {
        response = Json{{"ok", command(Json::parse(request))}}.dump(-1, ' ', false,
                                                                    Json::error_handler_t::replace);
    } catch (const std::exception &e) {
        response = Json{{"error", e.what()}}.dump(-1, ' ', false, Json::error_handler_t::replace);
    }
    return response.c_str();
}
extern "C" __declspec(dllexport) void sk_cancel(int flag) {
    interrupted = flag != 0;
    if (!flag)
        progress = 0;
}
extern "C" __declspec(dllexport) int sk_progress() {
    return progress;
}
extern "C" __declspec(dllexport) int sk_stream(int64_t at, int frames, float *out) {
    try {
        auto buffer = stream->render({at, at + frames});
        std::copy(buffer.begin(), buffer.end(), out);
        return frames;
    } catch (...) {
        return -1;
    }
}
extern "C" __declspec(dllexport) void sk_peaks(double start, double span, int width, float *out) {
    auto &d = editor.state.audio;
    auto end = d.frames();
    for (int x = 0; x < width; x++) {
        Frame a = std::clamp<Frame>(Frame(start + span * x / width), 0, end);
        Frame b = std::clamp<Frame>(std::max<Frame>(a + 1, Frame(start + span * (x + 1) / width)),
                                    a, end);
        for (int c = 0; c < d.channels; c++) {
            auto p = a < b ? d.peak({a, b}, c) : Peak{};
            auto gain = gainMultiplier((a + b) / 2, editor.state.selection, editor.pendingDB,
                                       d.rate, editor.gainFadeMS);
            *out++ = p.low * gain;
            *out++ = p.high * gain;
        }
    }
}
