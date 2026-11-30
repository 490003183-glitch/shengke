#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sk {
struct AutomationPoint {
    int64_t frame = 0;
    double value = 0;
};
struct AutomationCurve {
    double value = 0;
    std::vector<AutomationPoint> points;
    double at(int64_t frame) const;
    void put(int64_t frame, double value);
};
struct EffectParameter {
    uint32_t id = 0;
    std::string name, unit;
    double minimum = 0, maximum = 1;
    bool discrete = false, automatable = true;
    AutomationCurve curve;
};
struct HostedEffect {
    std::string format, path, identifier, name;
    bool bypass = false;
    std::vector<EffectParameter> parameters;
};
struct BranchTrack {
    bool mute = false, solo = false;
    // -96 is the explicit -infinity endpoint, not a residual low-level signal.
    AutomationCurve gain;
    std::vector<HostedEffect> effects;
};
struct BranchGraph {
    std::array<BranchTrack, 3> tracks;
    BranchGraph() {
        tracks[1].mute = tracks[2].mute = true;
    }
};
constexpr double branchSilenceDB = -96;
double branchGain(double db);
bool branchAudible(const BranchGraph &, int index);
class HostedProcessor {
  public:
    virtual ~HostedProcessor() = default;
    virtual int latency() const = 0;
    virtual std::vector<EffectParameter> parameters() = 0;
    virtual void process(const float *input, float *output, int frames, int64_t position,
                         const std::vector<EffectParameter> &) = 0;
};
using ProcessorFactory =
    std::function<std::unique_ptr<HostedProcessor>(const HostedEffect &, double, int)>;
std::vector<float> renderBranches(const std::vector<float> &, double rate, int channels,
                                  const BranchGraph &, const ProcessorFactory &,
                                  const std::function<void(double)> &progress = {},
                                  const std::function<bool()> &cancelled = {});
} // namespace sk
