#pragma once
#include "BranchPreview.hpp"
#include <deque>

namespace sk {
class BranchTrackMix {
    BranchSources bases;
    Document source;
    Range range;
    std::mutex mutex;
    BranchMixer mixer;
    BranchGraph graph;
    PreviewTracks desired, active;
    std::array<bool, 3> activeReady{}, wasAudible{};
    std::array<int, 3> fadeLeft{};
    PreviewTracks previous, failed;
    std::string warning;
    std::array<bool, 3> previousSilent{};
    bool first = true;
    int fade;
    std::shared_ptr<std::atomic<bool>> cancel;
  public:
    BranchTrackMix(Document doc, Range range, const PreviewTracks &tracks, const BranchGraph &graph,
                   std::shared_ptr<std::atomic<bool>> cancel, BranchSources bases)
        : bases(std::move(bases)), source(std::move(doc)), range(range), graph(graph), desired(tracks), active(tracks),
          fade(std::max(1, int(source.rate * .015))), cancel(std::move(cancel)) {
        mixer.configure(graph, source.rate, true);
    }
    void configure(const BranchGraph &g) {
        std::lock_guard<std::mutex> lock(mutex);
        graph = g;
        mixer.configure(g, source.rate);
    }
    void replace(const PreviewTracks &tracks) {
        std::lock_guard<std::mutex> lock(mutex);
        desired = tracks;
    }
    std::string takeWarning() {
        std::lock_guard<std::mutex> lock(mutex);
        std::string result;
        result.swap(warning);
        return result;
    }
    std::vector<float> read(Range r, std::array<float, 3> &peaks) {
        auto dry = source.samples(r);
        Frame offset = r.begin - range.begin;
        PreviewTracks target;
        std::array<bool, 3> audible;
        {
            std::lock_guard<std::mutex> lock(mutex);
            target = desired;
            for (int t = 0; t < 3; ++t) audible[t] = branchAudible(graph, t);
        }
        BranchStems stems;
        for (int t = 0; t < 3; ++t) {
            auto trackDry = [&] { return bases[t] ? bases[t]->samples(r) : dry; };
            bool needed = audible[t] || wasAudible[t];
            bool ready = !target[t];
            if (failed[t] != target[t]) failed[t].reset();
            if (target[t] && !failed[t]) {
                // The initial audible chain must deliver genuine processed audio.
                // During a live replacement the previous chain keeps supplying it.
                bool wait = (first && audible[t]) || (activeReady[t] && active[t] == target[t] && wasAudible[t]);
                try {
                    ready = target[t]->read(offset, int(r.size()), stems[t], wait, needed, *cancel);
                } catch (const std::exception &e) {
                    if (first || (activeReady[t] && target[t] == active[t] && wasAudible[t])) throw;
                    failed[t] = target[t];
                    std::lock_guard<std::mutex> lock(mutex);
                    warning = std::string("效果轨试听更新失败：") + e.what();
                }
            }
            if (ready && !target[t]) stems[t] = trackDry();
            if (ready && (target[t] != active[t] || !activeReady[t])) {
                previous[t] = active[t];
                previousSilent[t] = !activeReady[t] && active[t] != nullptr;
                fadeLeft[t] = first ? 0 : fade;
                active[t] = target[t];
                activeReady[t] = true;
            }
            if (!ready) {
                if (active[t] != target[t] && activeReady[t]) {
                    if (!active[t]) stems[t] = trackDry();
                    else active[t]->read(offset, int(r.size()), stems[t], false, needed, *cancel);
                } else if (!needed) {
                    activeReady[t] = false;
                }
                if (stems[t].empty()) stems[t].assign(dry.size(), 0);
            } else if (fadeLeft[t]) {
                std::vector<float> old;
                if (!previousSilent[t]) {
                    if (!previous[t]) old = trackDry();
                    else previous[t]->read(offset, int(r.size()), old, false, needed, *cancel);
                }
                for (Frame f = 0; f < r.size() && fadeLeft[t]; ++f, --fadeLeft[t]) {
                    float blend = 1.f - float(fadeLeft[t]) / fade;
                    for (int c = 0; c < source.channels; ++c) {
                        auto i = f * source.channels + c;
                        stems[t][i] = stems[t][i] * blend + (old.empty() ? 0 : old[i]) * (1 - blend);
                    }
                }
            }
            if (!fadeLeft[t]) previous[t].reset();
            wasAudible[t] = audible[t];
        }
        first = false;
        std::vector<float> values;
        {
            std::lock_guard<std::mutex> lock(mutex);
            values = mixer.mix(stems, source.channels, offset, r.size(), &peaks, offset);
        }
        return values;
    }
};
// A master insert consumes the summed tracks. The worker pulls only the upcoming
// mix and its own declared lookahead. Track meters stay on the source timeline.
class BranchOutputPath {
    struct Input {
        BranchTrackMix mix;
        std::mutex mutex;
        std::deque<std::pair<Range, std::array<float, 3>>> meters;
        Input(const Document &doc, Range range, const PreviewTracks &tracks, const BranchGraph &graph,
              const std::shared_ptr<std::atomic<bool>> &cancel, const BranchSources &bases)
            : mix(doc, range, tracks, graph, cancel, bases) {}
        std::vector<float> read(Range r) {
            std::array<float,3> p{};
            auto result = mix.read(r, p);
            std::lock_guard<std::mutex> lock(mutex);
            meters.emplace_back(r, p);
            return result;
        }
    };
    std::shared_ptr<std::atomic<bool>> stopped = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<Input> input;
    std::shared_ptr<PreviewTrack> master;
    Frame begin;
  public:
    BranchOutputPath(const Document &doc, Range range, Frame cursor, const PreviewTracks &tracks,
                     const BranchGraph &graph, const BranchSources &bases, NSArray *effects)
        : input(std::make_shared<Input>(doc, range, tracks, graph, stopped, bases)), begin(range.begin) {
        if (effects.count) {
            Frame start = PreviewTrack::warmStart(cursor, doc.rate);
            bool history = std::all_of(tracks.begin(), tracks.end(), [start](const auto &track) {
                return !track || track->canStart(start);
            });
            master = std::make_shared<PreviewTrack>(doc, range, cursor, effects,
                [in = input](Range r) { return in->read(r); }, history);
        }
    }
    void stop() { stopped->store(true); }
    ~BranchOutputPath() { stop(); }
    BranchTrackMix &mix() { return input->mix; }
    bool read(Range r, bool wait, const std::atomic<bool> &cancel, std::vector<float> &values,
              std::array<float,3> &peaks) {
        if (!master) { values = input->mix.read(r, peaks); return true; }
        bool ready = master->read(r.begin - begin, int(r.size()), values, wait, true, cancel);
        std::lock_guard<std::mutex> lock(input->mutex);
        while (!input->meters.empty() && input->meters.front().first.end <= r.begin)
            input->meters.pop_front();
        if (!ready) return false;
        peaks.fill(0);
        for (const auto &[at, p] : input->meters) {
            if (at.begin >= r.end) break;
            for (int i=0;i<3;++i) peaks[i] = std::max(peaks[i], p[i]);
        }
        return true;
    }
};

class BranchPlayback {
    Document source;
    Range range;
    PreviewTracks tracks;
    BranchGraph graph;
    BranchSources bases;
    std::shared_ptr<std::atomic<bool>> cancel;
    std::mutex mutex;
    std::shared_ptr<BranchOutputPath> active, pending, fading;
    NSArray *effects;
    bool prepare = true;
    int fadeLeft = 0;
    std::string warning;
  public:
    BranchPlayback(Document doc, Range range, PreviewTracks tracks, BranchGraph graph,
                   std::shared_ptr<std::atomic<bool>> cancel, BranchSources bases = {})
        : source(std::move(doc)), range(range), tracks(std::move(tracks)), graph(std::move(graph)),
          bases(std::move(bases)), cancel(std::move(cancel)), effects(effectListJSON(this->graph.master, true)) {}
    // Also wake upstream readers when the transport is cancelled during preroll.
    void stop() {
        cancel->store(true);
        std::lock_guard<std::mutex> lock(mutex);
        for (auto &p : {active,pending,fading}) if (p) p->stop();
    }
    void configure(const BranchGraph &g) {
        std::lock_guard<std::mutex> lock(mutex);
        graph = g;
        for (auto &p : {active,pending,fading}) if (p) p->mix().configure(g);
    }
    void replace(const PreviewTracks &next) {
        std::lock_guard<std::mutex> lock(mutex);
        tracks = next;
        for (auto &p : {active,pending,fading}) if (p) p->mix().replace(next);
    }
    void setMaster(const std::vector<HostedEffect> &next) {
        NSArray *list = effectListJSON(next, true);
        std::lock_guard<std::mutex> lock(mutex);
        if (![effects isEqual:list]) { effects = list; prepare = true; }
    }
    std::string takeWarning() {
        std::lock_guard<std::mutex> lock(mutex);
        if (!warning.empty()) { std::string value; value.swap(warning); return value; }
        return active ? active->mix().takeWarning() : "";
    }
    std::vector<float> read(Range r, std::array<float,3> &peaks) {
        std::shared_ptr<BranchOutputPath> old, next;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (cancel->load()) return std::vector<float>(r.size() * source.channels);
            if (prepare) {
                pending = std::make_shared<BranchOutputPath>(source, range, r.begin-range.begin,
                    tracks, graph, bases, effects);
                prepare = false;
            }
            old = active; next = pending;
        }
        std::vector<float> values;
        bool ready = false;
        if (next) {
            try { ready = next->read(r, !old, *cancel, values, peaks); }
            catch (const std::exception &e) {
                if (!old) throw;
                std::lock_guard<std::mutex> lock(mutex);
                warning = std::string("Master 更新失败：") + e.what();
                pending.reset();
            }
        }
        if (cancel->load()) return std::vector<float>(r.size()*source.channels);
        if (ready) {
            std::lock_guard<std::mutex> lock(mutex);
            fading = old; fadeLeft = old ? std::max(1, int(source.rate*.015)) : 0;
            active = next; pending.reset();
        } else if (!old || !old->read(r, true, *cancel, values, peaks)) {
            if (!cancel->load()) throw std::runtime_error("分路试听缓冲无效。");
            return std::vector<float>(r.size()*source.channels);
        }
        if (fadeLeft && fading) {
            std::vector<float> before; std::array<float,3> ignored{};
            if (fading->read(r, false, *cancel, before, ignored)) {
                double length = std::max(1, int(source.rate*.015));
                for (Frame f=0; f<r.size() && fadeLeft; ++f, --fadeLeft)
                    for (int c=0;c<source.channels;++c) {
                        size_t i = f*source.channels+c;
                        values[i] += float((before[i]-values[i])*fadeLeft/length);
                    }
            } else fadeLeft = 0;
            if (!fadeLeft) { std::lock_guard<std::mutex> lock(mutex); fading.reset(); }
        }
        auto dry = source.samples(r);
        Frame offset = r.begin - range.begin;
        Frame edgeFade = std::min<Frame>(llround(source.rate * .015), range.size() / 2);
        for (Frame f = 0; f < r.size(); ++f) {
            Frame edge = edgeFade, pos = offset + f;
            if (range.begin > 0) edge = std::min(edge, pos);
            if (range.end < source.frames()) edge = std::min(edge, range.size() - pos - 1);
            if (edge >= edgeFade) continue;
            double mix = edgeFade > 1 ? .5 - .5 * std::cos(M_PI * edge / (edgeFade - 1)) : 0;
            for (int c = 0; c < source.channels; ++c) {
                auto i = f * source.channels + c;
                values[i] = float(dry[i] * (1 - mix) + values[i] * mix);
            }
        }
        return values;
    }
};
} // namespace sk
