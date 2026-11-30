#pragma once
#include "Core.hpp"
#include <map>

namespace sk {
struct CompressorSettings {
    double thresholdDB = -24, ratio = 4, attackMS = 10, releaseMS = 120;
    double kneeDB = 6, makeupDB = 0;
};
struct ParallelSettings {
    std::string effect = "compressor";
    CompressorSettings compressor;
    double mix = .5, outputDB = 0;
};
enum class ParallelAudition { Dry, Wet, Mix };
// Versioned, audio-independent parameters for a future workflow action.
using ParallelParameters = std::map<std::string, std::string>;
ParallelParameters encodeParallel(const ParallelSettings &);
ParallelSettings decodeParallel(const ParallelParameters &);
void validateParallel(const ParallelSettings &);
double compressionReduction(double inputDB, const CompressorSettings &);
bool parallelIsIdentity(const ParallelSettings &);

struct ParallelBlock {
    std::vector<float> samples;
    double reductionDB = 0;
    float peaks[2] = {};
};
// Streaming preview and offline application share the same DSP, edge fades and compensation.
class ParallelProcessor {
  public:
    ParallelProcessor(Document, Range, const ParallelSettings &,
                      ParallelAudition = ParallelAudition::Mix,
                      const std::function<bool()> &cancelled = {});
    void set(const ParallelSettings &, ParallelAudition);
    ParallelBlock render(Frame count);
    Frame position() const {
        return cursor;
    }
    Frame latencyFrames() const {
        return lookahead;
    }

  private:
    struct Ramp {
        double value = 0, target = 0, step = 0;
        Frame remaining = 0;
        void reset(double);
        void to(double, Frame);
        double next();
    };
    Document source;
    Range range;
    Frame cursor, lookahead;
    double reduction = 0;
    Ramp threshold, ratio, knee, attack, release, makeup, dry, wet, output;
    void configure(const ParallelSettings &, ParallelAudition, bool smooth);
    void detect(double level);
};
Document parallelProcess(const Document &, Range, const ParallelSettings &,
                         const std::function<bool()> &cancelled = {},
                         const std::function<void(double)> &progress = {});
} // namespace sk
