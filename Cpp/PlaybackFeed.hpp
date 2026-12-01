#pragma once
#include "Core.hpp"
#include "Loudness.hpp"
#include <atomic>
#include <deque>
#include <mutex>
#import <AVFoundation/AVFoundation.h>

namespace sk {
struct PlaybackMeter {
    Frame begin = 0, end = 0;
    double reduction = 0;
    float peaks[2]{};
    std::array<float, 3> tracks{};
    LoudnessReading loudness;
};

// One serial producer owns decoding/DSP and buffer scheduling. Neither AppKit drawing
// nor a device's presentation latency may gate replenishment. Completion callbacks
// only enqueue work; they never render, stop the player, or wait for the UI.
class PlaybackFeed : public std::enable_shared_from_this<PlaybackFeed> {
  public:
    using Reader = std::function<std::vector<float>(Range, std::array<float, 3> &)>;
    struct Status {
        std::deque<PlaybackMeter> meters;
        std::string error;
        Frame scheduled = 0;
        bool started = false, finished = false;
        int outstanding = 0;
#ifdef SK_UI_CHECKS
        std::vector<float> samples;
#endif
    };
  private:
    AVAudioPlayerNode *player;
    AVAudioFormat *format;
    dispatch_queue_t queue;
    Reader reader;
    std::function<void(Frame)> seek;
    std::shared_ptr<std::atomic<bool>> cancelled;
    std::atomic<bool> paused{false};
    std::atomic<uint64_t> loudnessEpoch{0};
    LoudnessMeter loudness;
    uint64_t measuredEpoch = 0;
    Range range;
    Frame position, rendered = 0, block;
    int channels, outstanding = 0, target;
    bool looping, started = false;
    std::mutex statusMutex;
    Status status;

    void fill() {
        if (cancelled->load()) return;
        @autoreleasepool {
            try {
                while (outstanding < target && !cancelled->load()) {
                    if (position >= range.end) {
                        if (!looping) break;
                        position = range.begin;
                        if (seek) seek(position);
                    }
                    bool shortLoop = looping && range.size() < block;
                    Frame count = shortLoop ? block : std::min(block, range.end - position);
                    PlaybackMeter meter;
                    meter.begin = rendered;
                    meter.end = rendered + count;
                    auto values = reader(shortLoop ? range : Range{position, position + count}, meter.tracks);
                    if (cancelled->load()) return;
                    AVAudioPCMBuffer *buffer = [[AVAudioPCMBuffer alloc]
                        initWithPCMFormat:format frameCapacity:AVAudioFrameCount(count)];
                    // No zero padding: even a tail/loop shorter than 256 frames is exact.
                    buffer.frameLength = AVAudioFrameCount(count);
                    for (Frame f = 0; f < count; ++f) {
                        Frame at = shortLoop ? (position - range.begin + f) % range.size() : f;
                        for (int c = 0; c < channels; ++c) {
                            float value = values[size_t(at) * channels + c];
                            buffer.floatChannelData[c][f] = value;
                            if (c < 2) meter.peaks[c] = std::max(meter.peaks[c], std::abs(value));
                        }
                    }
                    if (channels == 1) meter.peaks[1] = meter.peaks[0];
                    auto epoch = loudnessEpoch.load();
                    if (epoch != measuredEpoch) { loudness.reset(epoch); measuredEpoch = epoch; }
                    if (shortLoop) {
                        std::vector<float> repeated(size_t(count) * channels);
                        for (Frame f = 0; f < count; ++f)
                            for (int c = 0; c < channels; ++c)
                                repeated[size_t(f) * channels + c] = buffer.floatChannelData[c][f];
                        loudness.add(repeated.data(), count);
                    } else loudness.add(values.data(), count);
                    meter.loudness = loudness.get();
                    if (shortLoop && seek) seek(range.begin);
                    position = shortLoop ? range.begin + (position - range.begin + count) % range.size()
                                         : position + count;
                    rendered += count;
                    ++outstanding;
                    {
                        std::lock_guard<std::mutex> lock(statusMutex);
                        status.scheduled = position;
                        status.outstanding = outstanding;
                        status.meters.push_back(meter);
                        // Bound UI telemetry even when the window's thread is blocked/minimized.
                        if (status.meters.size() > 512) status.meters.pop_front();
#ifdef SK_UI_CHECKS
                        for (Frame f = 0; f < count; ++f)
                            for (int c = 0; c < channels; ++c)
                                status.samples.push_back(buffer.floatChannelData[c][f]);
                        size_t limit = size_t(format.sampleRate * channels * 2);
                        if (status.samples.size() > limit)
                            status.samples.erase(status.samples.begin(), status.samples.end() - limit);
#endif
                    }
                    bool finalBuffer = !looping && position >= range.end;
                    std::weak_ptr<PlaybackFeed> weak = shared_from_this();
                    [player scheduleBuffer:buffer
                        // Only the final buffer waits for the output device to drain.
                        completionCallbackType:finalBuffer ? AVAudioPlayerNodeCompletionDataPlayedBack
                                                           : AVAudioPlayerNodeCompletionDataConsumed
                        completionHandler:^(AVAudioPlayerNodeCompletionCallbackType) {
                            if (auto feed = weak.lock()) {
                                dispatch_async(feed->queue, ^{
                                    if (feed->cancelled->load()) return;
                                    --feed->outstanding;
                                    if (finalBuffer) {
                                        std::lock_guard<std::mutex> lock(feed->statusMutex);
                                        feed->status.finished = true;
                                    }
                                    feed->fill();
                                });
                            }
                        }];
                }
                if (!started && outstanding && !cancelled->load()) {
                    started = true;
                    if (!paused.load()) [player play];
                    std::lock_guard<std::mutex> lock(statusMutex);
                    status.started = true;
                }
            } catch (const std::exception &e) {
                std::lock_guard<std::mutex> lock(statusMutex);
                status.error = e.what();
            }
        }
    }
  public:
    PlaybackFeed(AVAudioPlayerNode *node, double rate, int channels, Range range, Frame start,
                 bool loop, bool pitch, Reader reader, std::function<void(Frame)> seek,
                 std::shared_ptr<std::atomic<bool>> cancel)
        : player(node), reader(std::move(reader)), seek(std::move(seek)), cancelled(std::move(cancel)),
          loudness(rate, channels), range(range), position(start), channels(channels), looping(loop) {
        queue = dispatch_queue_create("local.shengke.playback",
            dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
        format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate channels:channels];
        block = (pitch ? 1024 : 512) * std::max<Frame>(1, std::llround(rate / 48000.));
        target = pitch ? 6 : 4;
    }
    void start(bool asynchronous) {
        auto self = shared_from_this();
        if (asynchronous) dispatch_async(queue, ^{ self->fill(); });
        else dispatch_sync(queue, ^{ self->fill(); });
    }
    void setPaused(bool value) {
        paused.store(value);
        auto self = shared_from_this();
        dispatch_async(queue, ^{
            if (self->cancelled->load()) return;
            if (self->paused.load()) [self->player pause];
            else if (self->started) [self->player play];
        });
    }
    uint64_t resetLoudness() { return loudnessEpoch.fetch_add(1) + 1; }
    void stop() {
        cancelled->store(true);
        // Drain before engine reconfiguration or another session can use this player.
        dispatch_sync(queue, ^{ [player stop]; });
    }
    Status takeStatus() {
        std::lock_guard<std::mutex> lock(statusMutex);
        Status result = status;
        status.meters.clear();
        return result;
    }
};
} // namespace sk
