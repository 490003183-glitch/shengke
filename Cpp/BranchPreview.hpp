#pragma once
#include "Core.hpp"
#include "PluginProcess.hpp"
#include "PreviewSocket.hpp"
#include <atomic>
#include <condition_variable>
#include <mutex>

namespace sk {
// One warm, isolated processor chain per wet track. The producer can get at most
// one second ahead. The second half of the ring keeps recent audio for locating.
using BranchSources = std::array<std::optional<Document>, 3>;
class PreviewTrack {
    struct State {
        std::mutex mutex;
        std::condition_variable changed;
        std::atomic<bool> cancelled{false};
        Frame start, until, wanted, ahead, capacity;
        int channels;
        std::vector<float> ring;
        std::string error;
        State(Frame start, Frame cursor, Frame lookAhead, int channels)
            : start(start), until(start), wanted(cursor), ahead(lookAhead),
              capacity(2 * ahead + previewPacketFrames), channels(channels), ring(capacity * channels) {}
        void transfer(Frame at, float *data, Frame frames, bool write) {
            while (frames) {
                Frame pos = at % capacity, count = std::min(frames, capacity - pos);
                auto slot = ring.data() + pos * channels;
                if (write) std::copy_n(data, count * channels, slot);
                else std::copy_n(slot, count * channels, data);
                data += count * channels; at += count; frames -= count;
            }
        }
    };
    std::shared_ptr<State> state;
  public:
    NSArray *const effects;
    using Input = std::function<std::vector<float>(Range)>;
    static Frame warmStart(Frame cursor, double rate) {
        return std::max<Frame>(0, cursor - std::llround(rate * .25)) / 128 * 128;
    }
    PreviewTrack(Document doc, Range range, Frame cursor, NSArray *effects, Input mixedInput = {},
                 bool warmHistory = true) : effects(effects) {
        // Warm a short history on seeks so dynamics do not start on an empty detector.
        Frame start = warmHistory ? warmStart(cursor, doc.rate) : cursor;
        bool liveEdit = false;
        for (NSDictionary *effect in effects) if (effect[@"editorLink"]) liveEdit = true;
        Frame ahead = liveEdit ? 512 : (mixedInput ? previewPacketFrames : std::max<Frame>(4096, llround(doc.rate)));
        auto s = state = std::make_shared<State>(start, cursor, ahead, doc.channels);
        NSDictionary *request = @{@"operation": @"stream", @"effects": effects, @"start": @(start),
            @"packet": @(liveEdit ? 512 : previewPacketFrames), @"frames": @(range.size()), @"rate": @(doc.rate), @"channels": @(doc.channels)};
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            @autoreleasepool {
                try {
                    auto cancelled = [s] { return s->cancelled.load() || pluginJobsStopping(); };
                    pluginJob(request, {}, {}, cancelled, [&](int fd) {
                        Frame in = start, out = start;
                        std::vector<float> block(previewPacketFrames * doc.channels);
                        while (out < range.size()) {
                            PreviewPacket msg{};
                            previewTransfer(fd, &msg, sizeof msg, false, cancelled);
                            if (msg.frames < 1 || msg.frames > previewPacketFrames)
                                throw std::runtime_error("试听插件缓冲长度无效。");
                            size_t bytes = msg.frames * doc.channels * sizeof(float);
                            if (msg.kind == PreviewMessage::input && in + msg.frames <= range.size()) {
                                Range raw{range.begin + in, range.begin + in + msg.frames};
                                auto samples = mixedInput ? mixedInput(raw) : doc.samples(raw);
                                previewTransfer(fd, samples.data(), bytes, true, cancelled);
                                in += msg.frames;
                            } else if (msg.kind == PreviewMessage::output && out + msg.frames <= range.size()) {
                                previewTransfer(fd, block.data(), bytes, false, cancelled);
                                std::unique_lock<std::mutex> lock(s->mutex);
                                while (!cancelled() && out >= s->wanted + s->ahead)
                                    s->changed.wait_for(lock, std::chrono::milliseconds(50));
                                if (cancelled()) throw std::runtime_error("试听已取消。");
                                s->transfer(out, block.data(), msg.frames, true);
                                out += msg.frames;
                                s->until = out;
                                s->changed.notify_all();
                            } else throw std::runtime_error("试听插件返回了无效区间。");
                        }
                    });
                } catch (const std::exception &e) {
                    std::lock_guard<std::mutex> lock(s->mutex);
                    s->error = e.what();
                    s->changed.notify_all();
                }
            }
        });
    }
    ~PreviewTrack() {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->cancelled = true;
        state->changed.notify_all();
    }
    bool canStart(Frame at) const {
        std::lock_guard<std::mutex> lock(state->mutex);
        return state->error.empty() && at >= std::max(state->start, state->until - state->capacity)
            && at <= std::max(state->until, state->wanted);
    }
    // Muted or newly changed chains may warm while the existing mix keeps playing.
    bool read(Frame at, int frames, std::vector<float> &dest, bool wait, bool audible,
              const std::atomic<bool> &cancel) {
        auto &s = *state;
        std::unique_lock<std::mutex> lock(s.mutex);
        s.wanted = at + frames;
        s.changed.notify_all();
        if (!audible) return false;
        while (wait && s.until < at + frames && s.error.empty() && !cancel.load() && !pluginJobsStopping())
            s.changed.wait_for(lock, std::chrono::milliseconds(5));
        if (cancel.load() || pluginJobsStopping()) return false;
        if (!s.error.empty()) throw std::runtime_error(s.error);
        if (at < std::max(s.start, s.until - s.capacity) || s.until < at + frames) return false;
        dest.resize(size_t(frames) * s.channels);
        s.transfer(at, dest.data(), frames, false);
        return true;
    }
};
using PreviewTracks = std::array<std::shared_ptr<PreviewTrack>, 3>;
inline PreviewTracks preparePreview(const Document &doc, Range range, Frame cursor,
                                    const BranchGraph &graph, PreviewTracks tracks, const BranchSources &bases = {}) {
    for (int i = 0; i < 3; ++i) {
        NSMutableArray *effects = [NSMutableArray array];
        for (auto &fx : graph.tracks[i].effects)
            if (!fx.bypass) [effects addObject:previewEffectJSON(fx)];
        if (!effects.count) tracks[i].reset();
        else if (!tracks[i] || ![tracks[i]->effects isEqual:effects] || !tracks[i]->canStart(cursor))
            tracks[i] = std::make_shared<PreviewTrack>(bases[i] ? *bases[i] : doc, range, cursor, [effects copy]);
    }
    return tracks;
}
} // namespace sk
