#include "BranchGraph.hpp"
#include "BranchPreset.hpp"
#include "PluginProcess.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace sk;
struct DelayCheck : HostedProcessor {
    std::vector<float> history;
    int at = 0, channels;
    DelayCheck(int c) : history(37 * c), channels(c) {}
    int latency() const override {
        return 37;
    }
    std::vector<EffectParameter> parameters() override {
        return {};
    }
    void process(const float *in, float *out, int n, int64_t,
                 const std::vector<EffectParameter> &) override {
        for (int f = 0; f < n; ++f) {
            for (int c = 0; c < channels; ++c) {
                out[f * channels + c] = history[at * channels + c];
                history[at * channels + c] = in[f * channels + c];
            }
            at = (at + 1) % 37;
        }
    }
};
int main() {
    @autoreleasepool {
        int count = 0;
        auto check = [&](bool ok, const char *name) {
            if (!ok)
                throw std::runtime_error(name);
            std::cout << "PASS " << ++count << " " << name << std::endl;
        };
        try {
            constexpr int rate = 48000, n = 48000;
            std::vector<float> input(n * 2);
            for (int f = 0; f < n; ++f) {
                input[f * 2] = .2 * std::sin(f * 997 * 6.283185307179586 / rate);
                input[f * 2 + 1] = input[f * 2] * .5;
            }
            auto factory = [](const HostedEffect &, double, int c) {
                return std::make_unique<DelayCheck>(c);
            };
            BranchGraph g;
            check(renderBranches(input, rate, 2, g, factory) == input,
                  "default graph preserves original audio exactly");
            g.tracks[1].mute = false;
            g.tracks[0].gain.value = g.tracks[1].gain.value = -6.020599913279624;
            check(renderBranches(input, rate, 2, g, factory) == input,
                  "two equal half-amplitude routes sum correctly");
            g.tracks[1].solo = true;
            g.tracks[1].gain.value = 0;
            g.tracks[1].effects.resize(2);
            check(renderBranches(input, rate, 2, g, factory) == input,
                  "serial insert latency and tail are compensated without duration change");
            g.tracks[1].gain.points = {{0, branchSilenceDB}, {n / 2, 0}, {n - 1, 18}};
            auto automated = renderBranches(input, rate, 2, g, factory);
            check(automated[0] == 0 && std::abs(automated[(n / 2) * 2] - input[(n / 2) * 2]) < 1e-6,
                  "gain automation includes exact silence and midpoint");
            check(std::abs(automated[(n - 1) * 2] / input[(n - 1) * 2] - std::pow(10., 18. / 20)) <
                      1e-4,
                  "gain automation reaches +18 dB");
            double ratioError = 0;
            for (int f = 0; f < n; ++f)
                ratioError = std::max(
                    ratioError, double(std::abs(automated[f * 2 + 1] - automated[f * 2] * .5)));
            check(ratioError == 0, "track gain preserves stereo relationship");
            g.tracks[1].mute = true;
            auto silent = renderBranches(input, rate, 2, g, factory);
            check(std::all_of(silent.begin(), silent.end(), [](float f) { return f == 0; }),
                  "muted solo track does not leak other routes");
            auto saved = graphJSON(g);
            auto restored = graphFromJSON(saved);
            check(restored.tracks[1].gain.points.size() == 3 &&
                      restored.tracks[1].effects.size() == 2,
                  "versioned graph round-trips automation and inserts");
            HostedEffect au;
            au.format = "AU";
            au.identifier = "aufx/dcmp/appl";
            au.name = "Apple Dynamics Processor";
            auto probe = pluginJob(@{
                @"operation" : @"inspect",
                @"effect" : effectJSON(au),
                @"rate" : @(rate),
                @"channels" : @2
            });
            au = effectFromJSON([probe.metadata[@"effects"] firstObject]);
            check(au.parameters.size() >= 7, "real Apple AU exposes parameters");
            BranchGraph live;
            live.tracks[0].mute = true;
            live.tracks[1].mute = false;
            live.tracks[1].effects = {au};
            auto render = [&](const BranchGraph &graph, const std::vector<float> &samples,
                              const std::function<bool()> &cancel = std::function<bool()>{}) {
                return pluginJob(
                           @{
                               @"operation" : @"render",
                               @"rate" : @(rate),
                               @"channels" : @2,
                               @"frames" : @(samples.size() / 2),
                               @"graph" : graphJSON(graph)
                           },
                           samples, {}, cancel)
                    .audio;
            };
            auto dry = render(live, input);
            check(!au.state.empty(), "AU complete state captured");
            auto stateOnly = au;
            stateOnly.parameters.clear();
            live.tracks[1].effects = {stateOnly};
            check(render(live, input) == dry, "AU complete state reloads without parameter list");
            live.tracks[1].effects = {au};
            BranchStems stems;
            auto stemsResult = pluginJob(
                                   @{
                                       @"operation" : @"stems",
                                       @"rate" : @(rate),
                                       @"channels" : @2,
                                       @"frames" : @(n),
                                       @"graph" : graphJSON(live)
                                   },
                                   input)
                                   .audio;
            for (int i = 0; i < 3; ++i)
                stems[i].assign(stemsResult.begin() + i * input.size(),
                                stemsResult.begin() + (i + 1) * input.size());
            BranchMixer mixer;
            mixer.configure(live, rate, true);
            check(mixer.mix(stems, 2, 0, n) == dry, "aligned stems mix equals official render");
            BranchStems constant;
            for (auto &s : constant)
                s.assign(4000, .25f);
            BranchGraph controls;
            mixer.configure(controls, rate, true);
            mixer.mix(constant, 2, 0, 1);
            controls.tracks[0].mute = true;
            mixer.configure(controls, rate);
            auto ramp = mixer.mix(constant, 2, 0, 1000);
            double jump = 0;
            for (int i = 2; i < 1000; ++i)
                jump = std::max(jump, double(std::abs(ramp[i] - ramp[i - 2])));
            check(ramp[0] > .24 && ramp.back() == 0 && jump < .001,
                  "live mute uses smooth 10-ms ramp to exact silence");
            check(branchGainPosition(0) == .5 && branchGainAtPosition(.5) == 0 &&
                      branchGainAtPosition(0) == branchSilenceDB && branchGainAtPosition(1) == 18,
                  "center-zero fader and envelope mapping");
            auto &parameters = live.tracks[1].effects[0].parameters;
            for (auto &p : parameters)
                if (p.id == 6)
                    p.curve.points = {{0, -12}, {n - 1, 6}};
            auto wet = render(live, input);
            auto energy = [](const auto &v, int a, int b) {
                double sum = 0;
                for (int f = a; f < b; ++f)
                    sum += double(v[f * 2]) * v[f * 2];
                return sum;
            };
            double early = energy(wet, 3000, 6000) / energy(dry, 3000, 6000),
                   late = energy(wet, 42000, 46000) / energy(dry, 42000, 46000);
            check(early < .2 && late > 1.5,
                  "real AU parameter automation changes rendered audio over time");
            live.tracks[1].effects[0].bypass = true;
            check(render(live, input) == input, "insert bypass renders original samples");
            HostedEffect vst;
            vst.format = "VST3";
            vst.path = "/Library/Audio/Plug-Ins/VST3/FabFilter Pro-Q 4.vst3";
            if ([[NSFileManager defaultManager] fileExistsAtPath:branchString(vst.path)]) {
                auto classes = pluginJob(@{
                    @"operation" : @"inspect",
                    @"effect" : effectJSON(vst),
                    @"rate" : @(rate),
                    @"channels" : @2
                });
                vst = effectFromJSON([classes.metadata[@"effects"] firstObject]);
                auto details = pluginJob(@{
                    @"operation" : @"inspect",
                    @"effect" : effectJSON(vst),
                    @"rate" : @(rate),
                    @"channels" : @2
                });
                vst = effectFromJSON([details.metadata[@"effects"] firstObject]);
                check(!vst.parameters.empty(),
                      "real VST3 class discovery and parameter controller");
                check(!vst.state.empty(), "real VST3 captures full component state");
                auto edited = pluginJob(@{
                    @"operation" : @"edit",
                    @"effect" : effectJSON(vst),
                    @"rate" : @(rate),
                    @"channels" : @2,
                    @"closeAfterSeconds" : @2,
                    @"screenshot" : [[[NSFileManager defaultManager] currentDirectoryPath]
                        stringByAppendingPathComponent:@"docs/local/fabfilter-editor-0.21.0.png"]
                });
                auto fromEditor = effectFromJSON(edited.metadata[@"effect"]);
                check(!fromEditor.state.empty() && !fromEditor.parameters.empty(),
                      "real FabFilter native editor opens and returns state on close");
                vst = fromEditor;
                live.tracks[1].effects = {vst};
                auto baseline = render(live, input);
                bool found = false;
                for (auto &p : live.tracks[1].effects[0].parameters)
                    if (p.name == "Output Invert Phase") {
                        p.curve.points = {{0, 0}, {n / 2, 0}, {n / 2 + 1, 1}, {n - 1, 1}};
                        found = true;
                    }
                check(found, "VST3 test parameter exists");
                auto flipped = render(live, input);
                double err = 0;
                for (int f = n * 3 / 4; f < n - 100; ++f)
                    err = std::max(err, double(std::abs(flipped[f * 2] + baseline[f * 2])));
                check(err < 1e-5 && energy(baseline, 1000, n - 1000) > .01,
                      "real VST3 processing and parameter automation affect audio");
                auto changed = vst;
                for (auto &p : changed.parameters)
                    if (p.name == "Output Invert Phase")
                        p.curve.value = 1;
                auto stored = pluginJob(@{
                    @"operation" : @"inspect",
                    @"effect" : effectJSON(changed),
                    @"rate" : @(rate),
                    @"channels" : @2
                });
                changed = effectFromJSON([stored.metadata[@"effects"] firstObject]);
                changed.parameters.clear();
                live.tracks[1].effects = {changed};
                auto restoredAudio = render(live, input);
                err = 0;
                for (size_t i = 2000; i < restoredAudio.size(); ++i)
                    err = std::max(err, double(std::abs(restoredAudio[i] + baseline[i])));
                check(err < 1e-5,
                      "VST3 changed DSP state survives reload without host parameter values");
                auto preset = branchPresetJSON(live, n, rate);
                auto roundTrip = branchPresetFromJSON(
                    [NSJSONSerialization
                        JSONObjectWithData:[NSJSONSerialization dataWithJSONObject:preset
                                                                           options:0
                                                                             error:nil]
                                   options:0
                                     error:nil],
                    n);
                check(render(roundTrip, input) == restoredAudio,
                      "saved branch preset recalls full FabFilter sound and track states");
            } else
                std::cout << "SKIP local FabFilter VST3 unavailable; not a bundled dependency\n";
            live.tracks[1].effects = {au};
            std::vector<float> longInput;
            for (int i = 0; i < 20; ++i)
                longInput.insert(longInput.end(), input.begin(), input.end());
            int polls = 0;
            bool cancelled = false;
            try {
                render(live, longInput, [&] { return ++polls > 2; });
            } catch (const std::exception &) {
                cancelled = true;
            }
            check(cancelled, "in-flight plugin job cancellation is handled");
            live.tracks[1].effects[0].identifier = "aufx/XXXX/appl";
            bool rejected = false;
            try {
                render(live, input);
            } catch (const std::exception &) {
                rejected = true;
            }
            check(rejected, "unavailable plugin fails without producing valid output");
            std::cout << "BRANCH AUDIO CHECKS PASSED: " << count << std::endl;
            return 0;
        } catch (const std::exception &e) {
            std::cerr << "BRANCH AUDIO FAIL after " << count << ": " << e.what() << std::endl;
            return 1;
        }
    }
}
