#pragma once
#include "BranchGraph.hpp"
#include "Core.hpp"
#include <mutex>

namespace sk {
// A playback-only snapshot. UI never exposes its editable graph to the producer.
class BranchPlayback {
    std::mutex mutex;
    Document source;
    Range range;
    std::shared_ptr<const BranchStems> stems, previous;
    BranchMixer mixer, oldMixer;
    int remaining = 0;
  public:
    BranchPlayback(Document source, Range range, std::shared_ptr<const BranchStems> stems,
                   const BranchGraph &graph)
        : source(std::move(source)), range(range), stems(std::move(stems)) {
        mixer.configure(graph, this->source.rate, true);
    }
    void configure(const BranchGraph &graph) {
        std::lock_guard<std::mutex> lock(mutex);
        mixer.configure(graph, source.rate);
    }
    void replace(std::shared_ptr<const BranchStems> next) {
        std::lock_guard<std::mutex> lock(mutex);
        previous = std::move(stems);
        oldMixer = mixer;
        remaining = std::max(1, int(source.rate * .015));
        stems = std::move(next);
    }
    std::vector<float> read(Range r, std::array<float, 3> &peaks) {
        std::lock_guard<std::mutex> lock(mutex);
        Frame offset = r.begin - range.begin;
        auto values = mixer.mix(*stems, source.channels, offset, r.size(), &peaks);
        if (previous) {
            std::array<float, 3> oldPeaks{};
            auto old = oldMixer.mix(*previous, source.channels, offset, r.size(), &oldPeaks);
            for (int t = 0; t < 3; ++t) peaks[t] = std::max(peaks[t], oldPeaks[t]);
            int fade = std::max(1, int(source.rate * .015));
            for (Frame f = 0; f < r.size() && remaining > 0; ++f, --remaining) {
                double blend = 1. - double(remaining) / fade;
                for (int c = 0; c < source.channels; ++c) {
                    size_t i = f * source.channels + c;
                    values[i] = float(old[i] * (1 - blend) + values[i] * blend);
                }
            }
            if (!remaining) previous.reset();
        }
        auto dry = source.samples(r);
        Frame fade = std::min<Frame>(llround(source.rate * .015), range.size() / 2);
        for (Frame f = 0; f < r.size(); ++f) {
            Frame local = offset + f, edge = fade;
            if (range.begin > 0 && local < fade) edge = local;
            if (range.end < source.frames() && local >= range.size() - fade)
                edge = std::min(edge, range.size() - 1 - local);
            double mix = edge < fade ? (fade > 1 ? .5 - .5 * std::cos(M_PI * edge / (fade - 1)) : 0) : 1;
            for (int c = 0; c < source.channels; ++c) {
                size_t i = f * source.channels + c;
                values[i] = float(dry[i] * (1 - mix) + values[i] * mix);
            }
        }
        return values;
    }
};
} // namespace sk
