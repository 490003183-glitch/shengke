#include "../Cpp/Core.hpp"
#include "../Cpp/LiveVolume.hpp"
#include "../Cpp/Loudness.hpp"
#include "../Cpp/BranchPlayback.hpp"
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
std::shared_ptr<LiveVolume> liveVolume;
Frame streamThrough = -1;
std::optional<AutomationCurve> draftVolume;
State renderSource;
Document renderedVolume;
std::shared_ptr<BranchPlayback> branchPlayback;
BranchGraph displayGraph;
Range playbackRange;
Json curveJSON(const AutomationCurve &c) {
    Json points = Json::array();
    for (auto &p : c.points) points.push_back({{"frame", p.frame}, {"value", p.value}});
    return {{"value",c.value},{"points",points}};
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
            {"volume",curveJSON(editor.state.volume)},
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
    e.state = j.value("state",std::string());
    e.controllerState = j.value("controllerState",std::string());
    e.bypass = j.value("bypass", false);
    for (const auto &p : j.value("parameters", Json::array())) {
        EffectParameter param;
        param.id = p.at("id");
        param.name = p.value("name",std::string());
        param.unit = p.value("unit",std::string());
        param.minimum = p.at("min");
        param.maximum = p.at("max");
        param.discrete = p.at("discrete");
        param.automatable = p.at("auto");
        param.curve = curve(p);
        e.parameters.push_back(param);
    }
    return e;
}
BranchGraph graphSpec(const Json &tracks) {
    BranchGraph graph;
    for (int i = 0; i < 3; i++) {
        auto &t = graph.tracks[i];
        const auto &s = tracks.at(i);
        t.faderDB = s.value("faderDB",0.);
        t.gain = curve(s);
        t.mute = s.at("mute");
        t.solo = s.at("solo");
        for (auto &fx : s.value("effects", Json::array()))
            t.effects.push_back(effectSpec(fx));
    }
    return graph;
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
    if (cmd == "inspect" || cmd == "editPlugin") {
        auto fx = effectSpec(j);
        Json list = Json::array();
        auto effects = cmd == "inspect" ? inspectHostedEffects(fx, j.at("rate"), j.at("ch")) :
            std::vector<HostedEffect>{editHostedEffect(fx, j.at("rate"), j.at("ch"), j.value("closeAfterSeconds",0.))};
        for (auto &e : effects) {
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
                                  {"points", curveJSON(p.curve).at("points")}});
            list.push_back({{"path", e.path},
                            {"id", e.identifier},
                            {"name", e.name},
                            {"bypass", e.bypass}, {"state", e.state}, {"controllerState", e.controllerState},
                            {"parameters", params}});
        }
        return list;
    }
    auto graph = graphSpec(j.at("tracks"));
    auto data = readPCM(path(j.at("input")), j.at("ch"));
    if (cmd == "stems") {
        for (int t = 0; t < 3; ++t) {
            auto g = graph;
            for (int i=0;i<3;++i) {
                auto &track=g.tracks[i];
                track.solo=false; track.mute=i!=t; track.gain={}; track.faderDB=0;
            }
            auto stem=renderBranches(data,j.at("rate"),j.at("ch"),g,createHostedProcessor,report,cancelled);
            writePCM(path(j.at("outputs").at(t)),stem);
        }
        return true;
    }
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
    if (cmd == "decode" || cmd == "inspect" || cmd == "mix" || cmd == "stems" || cmd == "editPlugin")
        return worker(cmd, j);
    if (cmd == "streamClose") { stream.reset(); liveVolume.reset(); return true; }
    if (cmd == "state")
        return state();
    if (cmd == "branchOpen" || cmd == "branchReplace") {
        auto stems=std::make_shared<BranchStems>();
        for (int i=0; i<3; ++i) {
            (*stems)[i]=readPCM(path(j.at("outputs").at(i)),d.channels);
            if ((*stems)[i].size()!=size_t(range(j).size())*d.channels)
                throw std::runtime_error("分路试听缓存长度有误。");
        }
        if (cmd=="branchReplace" && branchPlayback) branchPlayback->replace(stems);
        else {
            playbackRange=range(j);
            branchPlayback=std::make_shared<BranchPlayback>(d,playbackRange,stems,graphSpec(j.at("tracks")));
        }
        return true;
    }
    if (cmd=="branchConfig") { displayGraph=graphSpec(j.at("tracks")); if (branchPlayback) branchPlayback->configure(displayGraph); return true; }
    if (cmd=="branchClose") { branchPlayback.reset(); return true; }
    if (cmd=="volumeDraft") {
        draftVolume=curve(j);
        if(liveVolume) liveVolume->setCurve(*draftVolume);
        return true;
    }
    if (cmd=="volumeBegin") {
        if (editor.pendingDB != 0) {
            editor.flushGain();
            if(liveVolume) liveVolume->setSource(editor.state.volumeBase ? *editor.state.volumeBase : d,
                   editor.state.volume,editor.state.selection,editor.pendingDB,editor.gainFadeMS);
        }
        renderSource=editor.state; return state();
    }
    if (cmd=="volumeRender") {
        renderedVolume=renderVolumeCurve(renderSource,curve(j)); return true;
    }
    if (cmd=="volumeFinish") {
        if (d.revision == renderSource.audio.revision || (d.frames()==renderSource.audio.frames() && d.channels==renderSource.audio.channels && d.rate==renderSource.audio.rate &&
            std::equal(d.pieces.begin(),d.pieces.end(),renderSource.audio.pieces.begin(),renderSource.audio.pieces.end(),
                [](const Piece &a,const Piece &b){return a.asset==b.asset && a.offset==b.offset && a.count==b.count;}))) {
            renderedVolume.keys=d.keys;
            renderedVolume.markers=d.markers;
            editor.commitVolumeCurve(std::move(renderedVolume),curve(j));
        }
        draftVolume.reset(); renderSource={}; renderedVolume={};
        return state();
    }
    if (cmd=="volumeCancel") {
        draftVolume.reset(); renderSource={}; renderedVolume={};
        if(liveVolume) liveVolume->setCurve(editor.state.volume);
        return true;
    }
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
        if (liveVolume) liveVolume->setPending(editor.state.selection,editor.pendingDB,editor.gainFadeMS);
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
        } else if (action == "split") {
            auto frame = j.at("frame").get<Frame>();
            auto selection = splitKeyRegion(result, id, frame);
            editor.commit(std::move(result), selection, "分割 Key 块");
            return state();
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
            auto base = editor.state.volumeBase && !j.contains("normalize") ? *editor.state.volumeBase : preview;
            auto envelope = j.contains("normalize") ? AutomationCurve{} : draftVolume.value_or(editor.state.volume);
            liveVolume = std::make_shared<LiveVolume>(base,envelope,editor.state.selection,editor.pendingDB,editor.gainFadeMS);
            streamThrough = -1;
            auto reader = liveVolume;
            stream = std::make_unique<PitchStream>(preview, allowedPitchPlan(d, plan), Range{}, 0,
                                editor.gainFadeMS,[reader](Range r){ return reader->read(r); });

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
        if (!stream || !liveVolume) return -1;
        if (at != streamThrough) liveVolume->seek(at);
        streamThrough=at+frames;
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
            const auto &base = editor.state.volumeBase ? *editor.state.volumeBase : d;
            auto p = a >= b ? Peak{} : draftVolume ? volumePeak(base,{a,b},c,*draftVolume) : d.peak({a,b},c);
            auto gain = gainMultiplier((a + b) / 2, editor.state.selection, editor.pendingDB,
                                       d.rate, editor.gainFadeMS);
            *out++ = p.low * gain;
            *out++ = p.high * gain;
        }
    }
}

extern "C" __declspec(dllexport) void sk_branch_peaks(int index,int64_t origin,double start,double span,int width,float *out) {
    const auto &document=editor.state.audio;
    const auto &track=displayGraph.tracks.at(index);
    for(int x=0;x<width;++x) {
        auto a=std::clamp<Frame>(Frame(start+span*x/width),0,document.frames());
        auto b=std::clamp<Frame>(std::max(a+1,Frame(start+span*(x+1)/width)),a,document.frames());
        auto p=volumePeak(document,{a,b},0,track.gain,origin,track.faderDB);
        for(int c=1;c<document.channels;++c) p.add(volumePeak(document,{a,b},c,track.gain,origin,track.faderDB));
        *out++=p.low; *out++=p.high;
    }
}
extern "C" __declspec(dllexport) int sk_branch_stream(int64_t at,int frames,float *out,float *peaks) {
    try {
        std::array<float,3> peak{};
        auto values=branchPlayback->read({playbackRange.begin+at,playbackRange.begin+at+frames},peak);
        std::copy(values.begin(),values.end(),out);
        std::copy(peak.begin(),peak.end(),peaks);
        return frames;
    } catch (...) { return -1; }
}
extern "C" __declspec(dllexport) void *sk_meter_new(int rate,int channels) {
    try { return new LoudnessMeter(rate,channels); } catch(...) { return nullptr; }
}
extern "C" __declspec(dllexport) void sk_meter_free(LoudnessMeter *m) { delete m; }
extern "C" __declspec(dllexport) void sk_meter_feed(LoudnessMeter *m,const float *data,int frames,double *values) {
    if (!m) return;
    m->add(data,frames);
    auto r=m->get();
    values[0]=r.seconds; values[1]=r.momentary; values[2]=r.shortTerm; values[3]=r.integrated;
}
extern "C" __declspec(dllexport) void sk_meter_reset(LoudnessMeter *m) { if(m) m->reset(0); }
