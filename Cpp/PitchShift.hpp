#pragma once
#include "Core.hpp"
#include "KeyAnalysis.hpp"

namespace sk {
// Duration-preserving, linked-channel pitch shift. Cancellation leaves the source untouched.
Document transpose(const Document &, Range, double semitones,
                   const std::function<bool()> &cancelled = {});
// Serial, bounded playback renderer. Arbitrary seeks warm up only near the requested cursor.
// Keeps the source immutable; callers run render on a worker, never an audio callback.
class PitchStream {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    PitchStream(Document, const std::vector<PitchOperation> &, Range gainRange = {},
                double gainDB = 0, double gainFadeMS = 15,
                std::function<std::vector<float>(Range)> liveReader = {});
    ~PitchStream();
    std::vector<float> render(Range, const std::function<bool()> &cancelled = {});
    Frame processedFrames() const;
};
} // namespace sk
