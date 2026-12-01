#pragma once
#include "Core.hpp"
#include <mutex>

namespace sk {
// A thread-safe source reader shared by ordinary playback and the pitch worker.
// Updates change future input only; no player restart and no gain after the limiter.
class LiveVolume {
    struct Snapshot {
        Document source;
        AutomationCurve curve;
        Range pendingRange;
        double pendingDB = 0, fadeMS = 15;
        Frame start = 0, fade = 0;
        std::shared_ptr<const Snapshot> before;
        std::vector<float> read(Range r) const {
            auto values = source.samples(r);
            for (Frame f = r.begin; f < r.end; ++f) {
                double g = curveGain(curve.at(f)) *
                           gainMultiplier(f, pendingRange, pendingDB, source.rate, fadeMS);
                for (int c = 0; c < source.channels; ++c)
                    values[(f - r.begin) * source.channels + c] *= g;
            }
            if (before && r.begin < start + fade) {
                Range overlap{r.begin, std::min(r.end, start + fade)};
                auto old = before->read(overlap);
                for (Frame f = overlap.begin; f < overlap.end; ++f) {
                    double mix = std::clamp(double(f - start) / std::max<Frame>(1, fade), 0., 1.);
                    for (int c = 0; c < source.channels; ++c) {
                        size_t i = (f - r.begin) * source.channels + c;
                        values[i] = float(old[i] * (1 - mix) + values[i] * mix);
                    }
                }
            }
            return values;
        }
    };
    std::mutex mutex;
    std::shared_ptr<const Snapshot> current;
    Frame through = 0;
    unsigned updates = 0;
    static std::shared_ptr<const Snapshot> trim(std::shared_ptr<const Snapshot> s, Frame cutoff) {
        if (!s || !s->before)
            return s;
        auto copy = std::make_shared<Snapshot>(*s);
        copy->before = s->start + s->fade <= cutoff ? nullptr : trim(s->before, cutoff);
        return copy;
    }
    void publish(std::shared_ptr<Snapshot> next, bool immediate) {
        next->start = through;
        next->fade = immediate ? 0 : std::max<Frame>(1, std::llround(next->source.rate * .01));
        next->before = immediate                                      ? nullptr
                       : current->before && current->start == through ? current->before
                                                                      : current;
        // Keep a second of history for pitch input/dry-edge reads which overlap in time.
        // Bound retention while the mouse produces many edits; seeks start a fresh history.
        if (++updates % 32 == 0)
            next->before = trim(next->before, through - Frame(next->source.rate));
        current = std::move(next);
    }

  public:
    LiveVolume(Document source, AutomationCurve curve, Range pendingRange = {},
               double pendingDB = 0, double fadeMS = 15) {
        auto s = std::make_shared<Snapshot>();
        s->source = std::move(source);
        s->curve = std::move(curve);
        s->pendingRange = pendingRange;
        s->pendingDB = pendingDB;
        s->fadeMS = fadeMS;
        current = std::move(s);
    }
    void setCurve(AutomationCurve curve) {
        std::lock_guard<std::mutex> lock(mutex);
        auto next = std::make_shared<Snapshot>(*current);
        next->curve = std::move(curve);
        publish(std::move(next), false);
    }
    void setSource(Document source, AutomationCurve curve, Range range, double db, double fadeMS) {
        std::lock_guard<std::mutex> lock(mutex);
        auto next = std::make_shared<Snapshot>(*current);
        next->source = std::move(source);
        next->curve = std::move(curve);
        next->pendingRange = range;
        next->pendingDB = db;
        next->fadeMS = fadeMS;
        publish(std::move(next), false);
    }
    void setPending(Range range, double db, double fadeMS) {
        std::lock_guard<std::mutex> lock(mutex);
        if (current->pendingRange.begin == range.begin && current->pendingRange.end == range.end &&
            current->pendingDB == db && current->fadeMS == fadeMS)
            return;
        auto next = std::make_shared<Snapshot>(*current);
        next->pendingRange = range;
        next->pendingDB = db;
        next->fadeMS = fadeMS;
        publish(std::move(next), false);
    }
    void seek(Frame frame) {
        std::lock_guard<std::mutex> lock(mutex);
        through = frame;
        publish(std::make_shared<Snapshot>(*current), true);
    }
    std::vector<float> read(Range range) {
        std::shared_ptr<const Snapshot> snapshot;
        {
            std::lock_guard<std::mutex> lock(mutex);
            snapshot = current;
            through = std::max(through, range.end);
        }
        return snapshot->read(range);
    }
};
} // namespace sk
