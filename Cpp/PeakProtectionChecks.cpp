#include "AudioFile.hpp"
#include "PeakProtection.hpp"
#include "PitchShift.hpp"
#include <array>
#include <chrono>
#include <iostream>
using namespace sk;
namespace {
constexpr double pi = 3.14159265358979323846;
// Independent, denser and longer reconstruction than the production 16x/49-tap detector.
double independentPeak(const std::vector<float> &v, int ch) {
    static const auto kernel = [] {
        std::array<std::array<double, 129>, 32> out{};
        for (int p = 0; p < 32; ++p) {
            double sum = 0;
            for (int k = -64; k <= 64; ++k) {
                double x = k - p / 32., w = std::abs(x) < 64 ? .42 + .5 * std::cos(pi * x / 64) +
                                                                   .08 * std::cos(2 * pi * x / 64)
                                                             : 0;
                sum += out[p][k + 64] = (std::abs(x) < 1e-12 ? 1 : std::sin(pi * x) / (pi * x)) * w;
            }
            for (auto &x : out[p])
                x /= sum;
        }
        return out;
    }();
    Frame frames = v.size() / ch;
    double peak = 0;
    for (Frame f = -32; f < frames + 32; ++f)
        for (int c = 0; c < ch; ++c)
            for (int p = 0; p < 32; ++p) {
                double x = 0;
                for (int k = -64; k <= 64; ++k)
                    if (f + k >= 0 && f + k < frames)
                        x += v[size_t(f + k) * ch + c] * kernel[p][k + 64];
                peak = std::max(peak, std::abs(x));
            }
    return peak;
}
double difference(const std::vector<float> &a, const std::vector<float> &b) {
    if (a.size() != b.size())
        return 100;
    double e = 0;
    for (size_t i = 0; i < a.size(); ++i)
        e = std::max(e, double(std::abs(a[i] - b[i])));
    return e;
}
} // namespace
int main(int argc, char **argv) {
    int checks = 0;
    auto check = [&](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++checks << " " << name << std::endl;
    };
    try {
        if (argc < 2)
            throw std::runtime_error("Pass isolated artifact directory");
        std::filesystem::path folder = argv[1];
        std::filesystem::create_directories(folder);
        constexpr Frame rate = 48000, frames = 14400;
        std::vector<float> v(frames * 2);
        for (Frame f = 0; f < frames; ++f) {
            float x =
                2.4 * std::sin(2 * pi * 997 * f / rate) + .8 * std::sin(2 * pi * 11327 * f / rate);
            if (f % 2800 < 8)
                x += 2;
            v[f * 2] = x;
            v[f * 2 + 1] = x * .5f;
        }
        auto d = Document::from(rate, 2, v);
        if (argc > 2) {
            std::vector<float> isp(4096);
            for (size_t i = 0; i < isp.size(); ++i)
                isp[i] = i % 4 < 2 ? .99f : -.99f;
            auto inter = Document::from(rate, 1, isp);
            check(independentPeak(isp, 1) > 1.3 && inter.peak({0, 4096}, 0).high < 1,
                  "fixture has real intersample overs despite sub-unity samples");
            auto protectedISP = transpose(inter, {0, 4096}, .01);
            double p = independentPeak(protectedISP.samples({0, 4096}), 1);
            std::cout << "ISP fixture final: " << 20 * std::log10(p) << " dBTP" << std::endl;
            check(p <= pitchPeakCeiling + 1e-5,
                  "intersample overs are controlled after final reconstruction");
            Range gainRange{1000, frames - 1000};
            PitchStream pending(d, {{{0, frames}, 3}}, gainRange, 6, 15);
            auto heard = pending.render({0, frames});
            auto committed = transpose(gain(d, gainRange, 6, 15), {0, frames}, 3);
            check(difference(heard, committed.samples({0, frames})) < 1e-5,
                  "pending gain is applied before limiting exactly like committed gain");
            check(independentPeak(heard, 2) <= pitchPeakCeiling + 1e-5,
                  "pending positive gain cannot reintroduce output overs");
            auto second =
                Document::from(rate, 2, std::vector<float>(v.begin(), v.begin() + rate / 4 * 2));
            auto longSong = second;
            longSong.pieces.clear();
            for (int i = 0; i < 480; ++i)
                longSong.pieces.push_back(second.pieces[0]);
            PitchStream seek(longSong, {{{0, longSong.frames()}, 3}});
            Frame cursor = Frame(118) * rate;
            auto then = std::chrono::steady_clock::now();
            auto tail = seek.render({cursor, cursor + 4096});
            std::cout << "Late protected seek: "
                      << std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - then)
                             .count()
                      << " ms, input frames " << seek.processedFrames() << std::endl;
            check(seek.processedFrames() < rate * 2 &&
                      independentPeak(tail, 2) <= pitchPeakCeiling + 1e-5,
                  "late seek uses bounded warmup and returns protected output");
            for (int sr : {44100, 96000}) {
                auto resampledRate =
                    Document::from(sr, 2, std::vector<float>(v.begin(), v.begin() + 8192));
                auto processed = transpose(resampledRate, {0, 4096}, -12);
                check(processed.frames() == 4096 && independentPeak(processed.samples({0, 4096}),
                                                                    2) <= pitchPeakCeiling + 1e-5,
                      "pitch protection remains bounded at alternate sample rate");
            }
            std::cout << "PEAK EXTRA CHECKS PASSED: " << checks << std::endl;
            return 0;
        }
        check(d.peak({0, frames}, 0).high > 2 &&
                  gain(d, {0, frames}, 6, 0).peak({0, frames}, 0).high > 4,
              "float storage and gain preserve samples above unity before protection");
        // A quiet impulse verifies complete oversampler + limiter latency compensation.
        for (int sampleRate : {44100, 48000, 96000}) {
            OversampledPitchLimiter limiter(sampleRate, 2);
            Frame delay = limiter.latencyFrames();
            std::vector<float> impulse((4096 + delay) * 2);
            impulse[1000 * 2] = .05;
            impulse[1000 * 2 + 1] = .025;
            auto result = limiter.process(impulse);
            size_t at = 0;
            float best = 0;
            for (size_t i = 0; i < result.size() / 2; ++i)
                if (std::abs(result[i * 2]) > best) {
                    best = std::abs(result[i * 2]);
                    at = i;
                }
            check(at == size_t(1000 + delay) && best <= .05001,
                  "FIR and limiter latency aligned at supported sample rate");
        }
        auto start = std::chrono::steady_clock::now();
        auto applied = transpose(d, {0, frames}, 7);
        auto full = applied.samples({0, frames});
        double peak = independentPeak(full, 2);
        std::cout << "Full output independent true peak: " << 20 * std::log10(peak)
                  << " dBTP; render "
                  << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()
                  << " s" << std::endl;
        check(peak <= pitchPeakCeiling + 1e-5,
              "post-downsample final output passes independent 32x true-peak detection");
        check(applied.frames() == frames && applied.rate == rate && applied.channels == 2,
              "exact frame count duration and channels retained");
        double ratioError = 0;
        for (size_t i = 0; i < full.size(); i += 2)
            ratioError = std::max(ratioError, double(std::abs(full[i + 1] - .5f * full[i])));
        check(ratioError < 2e-5, "stereo linked gain preserves a constant channel ratio");
        PitchStream stream(d, {{{0, frames}, 7}});
        std::vector<float> streamed;
        for (Frame at = 0; at < frames;) {
            Frame n = std::min<Frame>(frames - at, at % 3 == 0 ? 127 : 3001);
            auto block = stream.render({at, at + n});
            streamed.insert(streamed.end(), block.begin(), block.end());
            at += n;
        }
        std::cout << "Caller block-size error: " << difference(full, streamed) << std::endl;
        check(difference(full, streamed) < 1e-5,
              "continuous state is independent of playback buffer boundaries");
        check(transpose(d, {0, frames}, 0).samples({0, frames}) == v,
              "zero-semitone audio is not protected or changed");
        auto partial = d;
        partial.keys.excluded = {{6500, 7600}};
        auto plan = std::vector<PitchOperation>{{{2000, 12000}, -3}};
        auto result = transposePlan(partial, plan);
        check(result.samples({0, 2000}) == d.samples({0, 2000}) &&
                  result.samples({6500, 7600}) == d.samples({6500, 7600}) &&
                  result.samples({12000, frames}) == d.samples({12000, frames}),
              "outside and excluded samples stay bit exact even when over ceiling");
        check(independentPeak(result.samples({2000, 6500}), 2) <= pitchPeakCeiling + 1e-5 &&
                  independentPeak(result.samples({7600, 12000}), 2) <= pitchPeakCeiling + 1e-5,
              "entire processed selections including both 15ms edges are limited");
        double edgeJump = std::abs(result.samples({1999, 2001})[2] - v[1999 * 2]);
        double joinPeak = independentPeak(result.samples({1900, 2100}), 2);
        std::cout << "Untouched-hot-source join: step " << edgeJump << ", context peak "
                  << 20 * std::log10(joinPeak) << " dBTP (outside retained)" << std::endl;
        PitchStream preview(partial, plan);
        auto previewPart = preview.render({2000, 10000});
        check(difference(previewPart, result.samples({2000, 10000})) < 1e-5,
              "selection preview matches applied protection and edge order");
        auto croppedPreview = transposePlan(partial, plan, {}, 10000);
        check(difference(croppedPreview.samples({2000, 9500}), result.samples({2000, 9500})) < 1e-5,
              "independent preview preserves full operation boundaries");
        Editor e;
        e.load(d);
        e.commit(applied, {0, frames}, "移调");
        e.undo();
        check(e.state.audio.samples({0, frames}) == v && !e.canUndo() && e.canRedo(),
              "one undo restores original over-unity float samples");
        e.redo();
        check(e.state.audio.samples({0, frames}) == full,
              "one redo restores final protected audio");
        int calls = 0;
        bool cancelled = false;
        try {
            transpose(d, {0, frames}, 2, [&] { return ++calls > 3; });
        } catch (const std::exception &) {
            cancelled = true;
        }
        check(cancelled && d.samples({0, frames}) == v, "cancellation leaves source unmodified");
        for (Frame n : {Frame(1), Frame(13)}) {
            auto tiny = Document::from(rate, 1, std::vector<float>(size_t(n), 2));
            auto changed = transpose(tiny, {0, n}, 2);
            check(changed.frames() == n &&
                      independentPeak(changed.samples({0, n}), 1) <= pitchPeakCeiling + 1e-5,
                  "short selection flush retains exact length and bounded tail");
        }
        std::vector<float> quiet(frames);
        for (Frame f = 0; f < frames; ++f)
            quiet[f] = .05 * std::sin(2 * pi * 997 * f / rate);
        OversampledPitchLimiter q(rate, 1);
        auto padded = quiet;
        padded.resize(frames + q.latencyFrames());
        auto limited = q.process(padded);
        double rmsA = 0, rmsB = 0;
        for (Frame f = 200; f < frames - 200; ++f) {
            rmsA += quiet[f] * quiet[f];
            rmsB += limited[f + q.latencyFrames()] * limited[f + q.latencyFrames()];
        }
        check(std::abs(10 * std::log10(rmsB / rmsA)) < .01, "quiet signal receives no makeup gain");
        for (bool floating : {false, true}) {
            auto file = folder / (floating ? "protected-float.wav" : "protected-24.wav");
            writeAudio(applied, file, Encoding::pcm(rate, 2, floating ? 32 : 24, floating), nullptr,
                       true);
            auto back = readAudio(file);
            check(back.frames() == frames && back.channels == 2 && back.rate == rate &&
                      independentPeak(back.samples({0, frames}), 2) <= pitchPeakCeiling + 1e-5,
                  "associated WAV save/re-read retains duration and true-peak target");
        }
        auto peakData = applied.peak({0, frames}, 0);
        check(peakData.high <= pitchPeakCeiling && peakData.low >= -pitchPeakCeiling,
              "waveform peak cache uses protected output");
        std::cout << "PEAK PROTECTION CHECKS PASSED: " << checks << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "PEAK PROTECTION FAIL after " << checks << ": " << e.what() << std::endl;
        return 1;
    }
}
