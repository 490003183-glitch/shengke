#pragma once
#include "Automation.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sk {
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
    std::string editorLink; // Runtime identity, omitted from files and presets.
    // Opaque manufacturer state, base64 encoded; parameters retain host automation.
    std::string state, controllerState;
    std::vector<EffectParameter> parameters;
};
struct BranchTrack {
    bool mute = false, solo = false;
    bool muteBeforeSolo = false;
    void setSolo(bool on) {
        if (on == solo) return;
        if (on) { muteBeforeSolo = mute; mute = false; }
        else { mute = muteBeforeSolo; muteBeforeSolo = false; }
        solo = on;
    }
    void setMute(bool on) {
        mute = on;
        if (on) solo = false;
        muteBeforeSolo = false;
    }
    // -96 is the explicit -infinity endpoint, not a residual low-level signal.
    double faderDB = 0;
    AutomationCurve gain;
    std::vector<HostedEffect> effects;
};
struct BranchGraph {
    std::array<BranchTrack, 3> tracks;
    std::vector<HostedEffect> master;
    std::vector<HostedEffect> &inserts(int bus) { return bus == 3 ? master : tracks.at(bus).effects; }
    const std::vector<HostedEffect> &inserts(int bus) const { return bus == 3 ? master : tracks.at(bus).effects; }
    BranchGraph() {
        tracks[1].mute = tracks[2].mute = true;
    }
};
bool branchAudible(const BranchGraph &, int index);
using BranchStems = std::array<std::vector<float>, 3>;
class BranchMixer {
    BranchGraph graph;
    std::array<double, 3> gains{};
    int ramp = 0, rampLength = 480;
    bool initial = true;

  public:
    void configure(const BranchGraph &, double rate, bool immediate = false);
    std::vector<float> mix(const BranchStems &, int channels, int64_t offset, int64_t frames,
                           std::array<float, 3> *peaks = nullptr, int64_t stemOrigin = 0);
};
class HostedProcessor {
  public:
    virtual ~HostedProcessor() = default;
    virtual int latency() const = 0;
    virtual std::vector<EffectParameter> parameters() = 0;
    virtual void saveState(HostedEffect &) {}
    virtual void parameterChanged(const EffectParameter &) {}
    virtual void process(const float *input, float *output, int frames, int64_t position,
                         const std::vector<EffectParameter> &) = 0;
};
using ProcessorFactory =
    std::function<std::unique_ptr<HostedProcessor>(const HostedEffect &, double, int)>;
std::vector<float> renderBranches(const std::vector<float> &, double rate, int channels,
                                  const BranchGraph &, const ProcessorFactory &,
                                  const std::function<void(double)> &progress = {},
                                  const std::function<bool()> &cancelled = {},
                                  const BranchStems *trackInputs = nullptr);
} // namespace sk
