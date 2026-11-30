#include "AudioDevices.hpp"
#include "AudioFile.hpp"
#include "Core.hpp"
#include "KeyAnalysis.hpp"
#include "KeyFixtures.hpp"
#include "ParallelProcessing.hpp"
#include "PitchShift.hpp"
#include "ReferenceTone.hpp"
#include <Accelerate/Accelerate.h>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace sk;
int assertions = 0, failures = 0;
void expect(bool pass, const std::string &message) {
    ++assertions;
    if (!pass) {
        ++failures;
        std::cerr << "FAIL " << message << "\n";
    }
}
Document signal(double rate = 48000, int channels = 2, Frame count = 48000) {
    std::vector<float> v(size_t(count) * channels);
    for (Frame i = 0; i < count; ++i)
        for (int c = 0; c < channels; ++c)
            v[size_t(i) * channels + c] =
                float(sin(i * 2 * 3.141592653589793 * 440 / rate)) * (c ? .3f : .6f);
    return Document::from(rate, channels, std::move(v));
}
int main() {
    std::string pattern =
        (std::filesystem::temp_directory_path() / "ShengkeCPPChecks-XXXXXX").string();
    std::vector<char> p(pattern.begin(), pattern.end());
    p.push_back(0);
    char *temp = mkdtemp(p.data());
    if (!temp)
        return 2;
    std::filesystem::path folder = temp;
    auto group = [&](const std::string &name, auto test) {
        int before = failures;
        try {
            test();
        } catch (const std::exception &e) {
            ++failures;
            std::cerr << "FAIL " << name << ": " << e.what() << "\n";
        }
        std::cout << (failures == before ? "PASS " : "FAIL ") << name << "\n";
    };
    group("shared pieces / edit history / clipboard / marker preservation", [] {
        auto d = signal();
        d.markers = {{100, "a"}, {30000, "b"}};
        Editor e;
        e.load(d);
        e.select({1000, 6000});
        e.copy();
        e.remove();
        expect(e.state.audio.frames() == d.frames() - 5000 - 720,
               "middle deletion overlaps 720 frames");
        auto changed = e.state.audio.samples({0, e.state.audio.frames()});
        e.undo();
        expect(e.state.audio.samples({0, d.frames()}) == d.samples({0, d.frames()}) && !e.dirty(),
               "one undo restores samples and saved state");
        expect(e.state.selection.begin == 1000 && e.state.selection.end == 6000,
               "selection restored");
        e.redo();
        expect(e.state.audio.samples({0, e.state.audio.frames()}) == changed, "redo exact");
        e.undo();
        e.select({0, 0});
        e.paste();
        expect(e.state.audio.samples({0, 5000}) == d.samples({1000, 6000}), "clipboard exact");
        e.undo();
        expect(e.state.audio.markers[1].frame == 30000, "markers restored");
    });
    group("delete smooth boundaries / head fade / tiny ranges", [] {
        for (double rate : {44100., 48000., 96000.}) {
            Frame n = llround(rate * .015);
            std::vector<float> samples(12000 * 2);
            for (Frame f = 0; f < 12000; ++f) {
                float value = f < 5000 ? .6f : f < 7000 ? 8.f : -.4f;
                samples[size_t(f) * 2] = value;
                samples[size_t(f) * 2 + 1] = -value * .5f;
            }
            auto d = Document::from(rate, 2, samples);
            auto result = erase(d, {5000, 7000});
            expect(result.overlap == n && result.audio.frames() == 10000 - n, "crossfade duration");
            auto v = result.audio.samples({0, result.audio.frames()});
            float jump = 0;
            for (size_t i = 2; i < v.size(); i += 2) {
                jump = std::max(jump, abs(v[i] - v[i - 2]));
                expect(abs(v[i + 1] + v[i] * .5f) < 1e-7, "stereo linkage");
            }
            expect(jump < .003, "discontinuity reduced");
            expect(v[size_t(5000 - n) * 2] == .6f && v[size_t(4999) * 2] == -.4f,
                   "overlap endpoints unchanged");
            auto head = erase(d, {0, 1000}).audio;
            auto h = head.samples({0, head.frames()});
            expect(h[0] == 0 && h[size_t(n - 1) * 2] == .6f, "head 15ms endpoints");
            expect(head.samples({n, head.frames()}) == d.samples({1000 + n, d.frames()}),
                   "head fade outside unchanged");
        }
        for (Frame left : {0, 1, 2, 10, 720})
            for (Frame right : {0, 1, 2, 10, 720}) {
                auto d = Document::from(48000, 1, std::vector<float>(left + right + 1, .5));
                auto r = erase(d, {left, left + 1});
                expect(r.audio.frames() ==
                           left + right - (left && right ? std::min({left, right, Frame(720)}) : 0),
                       "tiny deletion length");
                expect(r.cursor >= 0 && r.cursor <= r.audio.frames(), "tiny cursor valid");
            }
    });
    group("selection gain / effects / undo", [] {
        Editor e;
        e.load(signal());
        auto before = e.state.audio.samples({0, 48000});
        e.select({1000, 40000});
        for (int i = 0; i < 12; ++i)
            e.adjustGain(-.5);
        expect(e.pendingDB == -6 && e.state.audio.samples({0, 48000}) == before,
               "pending gain is non-destructive");
        e.flushGain();
        auto v = e.state.audio.samples({0, 48000});
        expect(v[2000] == before[2000] && v[79998] == before[79998],
               "gain joins unchanged endpoints");
        expect(abs(v[20000] - before[20000] * pow(10, -6. / 20)) < 1e-7, "gain interior correct");
        e.undo();
        expect(!e.dirty() && e.state.audio.samples({0, 48000}) == before, "gain undo exact");
        auto reverse = effect(effect(e.state.audio, {10, 40000}, Effect::Reverse), {10, 40000},
                              Effect::Reverse);
        expect(reverse.samples({0, 48000}) == before, "reverse twice exact");
        auto normalized = effect(e.state.audio, {0, 48000}, Effect::Normalize, -3);
        auto peak = normalized.peak({0, 48000}, 0);
        expect(abs(20 * log10(peak.high) + 3) < .01, "normalize peak target");
    });
    group("pointer-anchored zoom / time fields", [] {
        Editor e;
        e.load(signal());
        double x = e.viewStart + .37 * e.viewLength;
        e.zoom(2, x);
        expect(abs((x - e.viewStart) / e.viewLength - .37) < 1e-12, "anchored wheel zoom");
        e.viewStart = 10000.1;
        e.viewLength = 12.3;
        x = e.viewStart + .37 * e.viewLength;
        for (int i = 0; i < 20; ++i)
            e.zoom(1.01, x);
        expect(abs((x - e.viewStart) / e.viewLength - .37) < 1e-9, "fractional anchor stable");
        expect(parseTime("00:01:02.500", 48000) == 3000000, "clock parser");
        expect(parseTime("123", 48000, true) == 123, "sample parser");
    });
    group("usage notes persist across versions", [&] {
        auto p = folder / "notes.md";
        Notes a(p, "0.5.1");
        a.save("中文建议\n保留旧内容");
        Notes b(p, "0.6.0-cpp");
        expect(b.body == a.body, "upgrade retains body");
        auto imported = folder / "import.md";
        std::ofstream(imported) << "追加建议";
        b.importFile(imported);
        expect(b.body == a.body + "\n\n追加建议", "import appends");
    });
    group("file encodings / mono-stereo / full readback", [&] {
        for (double rate : {44100., 48000., 96000.})
            for (int channels : {1, 2}) {
                auto d = signal(rate, channels, Frame(rate));
                auto encodings = copyFormats(d);
                encodings.push_back(Encoding::pcm(rate, channels, 64, true));
                for (auto &e : encodings) {
                    std::cout << "FORMAT " << rate << " " << channels << " " << e.label() << "\n";
                    auto path = folder / ("audio-" + std::to_string(int(rate)) + "-" +
                                          std::to_string(channels) + "-" +
                                          std::to_string(e.format.mFormatID) + "-" +
                                          std::to_string(e.bits) + "." + e.extension());
                    writeAudio(d, path, e);
                    auto format = Encoding::inspect(path);
                    auto back = readAudio(path);
                    expect(format.container == e.container &&
                               format.format.mFormatID == e.format.mFormatID,
                           "actual container and codec");
                    expect(back.channels == channels && back.rate == rate,
                           "sample rate and channels");
                    bool lossy = e.format.mFormatID == kAudioFormatMPEG4AAC ||
                                 e.format.mFormatID == kAudioFormatMPEGLayer3;
                    expect(abs(back.frames() - d.frames()) <= (lossy ? 2304 : 0),
                           "format duration");
                    if (!lossy) {
                        auto x = d.samples({0, d.frames()}), y = back.samples({0, back.frames()});
                        float error = 0;
                        for (size_t i = 0; i < x.size(); ++i)
                            error = std::max(error, abs(x[i] - y[i]));
                        expect(error <= (e.bits == 16 ? 1.f / 32768 : 1.f / 8388608),
                               "lossless sample error");
                    }
                    Source source(path);
                    auto edit = d.crop({100, 10000});
                    writeAudio(edit, path, source.encoding, &source);
                    expect(readAudio(path).frames() >= edit.frames() - 2304,
                           "source overwrite readable");
                }
            }
    });
    group("write protections / external change / exclusive output", [&] {
        auto d = signal();
        auto path = folder / "protected.wav";
        writeAudio(d, path, Encoding::pcm(48000, 2));
        Source src(path);
        std::ofstream(path) << "changed externally";
        bool refused = false;
        try {
            writeAudio(d, path, src.encoding, &src);
        } catch (...) {
            refused = true;
        }
        expect(refused, "external change refuses overwrite");
        std::ifstream in(path);
        std::string text;
        std::getline(in, text);
        expect(text == "changed externally", "external bytes retained");
        refused = false;
        try {
            writeAudio(d, path, Encoding::pcm(48000, 2), nullptr, true);
        } catch (...) {
            refused = true;
        }
        expect(refused, "exclusive output refuses existing destination");
    });
    group("drag output 48k 24bit stereo / fades / resampling", [&] {
        for (double rate : {44100., 48000., 96000.})
            for (int ch : {1, 2}) {
                auto d = signal(rate, ch, Frame(rate));
                auto clip = exportClip(d, {Frame(rate / 4), Frame(rate * .75)});
                expect(clip.rate == 48000 && clip.channels == 2 && clip.frames() == 24000,
                       "drag fixed format and duration");
                auto v = clip.samples({0, clip.frames()});
                expect(v[0] == 0 && v[v.size() - 2] == 0, "clip faded endpoints");
                float error = 0;
                for (int i = 1500; i < 22500; ++i)
                    error = std::max(
                        error,
                        abs(v[i * 2] - float(sin(i * 2 * 3.141592653589793 * 440 / 48000)) * .6f));
                expect(error < .015, "resampling tone amplitude and phase");
                if (ch == 1)
                    for (size_t i = 0; i < v.size(); i += 2)
                        expect(v[i] == v[i + 1], "mono duplicated");
                auto path = folder / ("clip-" + std::to_string(int(rate)) + "-" +
                                      std::to_string(ch) + ".wav");
                writeAudio(clip, path, Encoding::pcm(48000, 2), nullptr, true);
                expect(Encoding::inspect(path).bits == 24 && readAudio(path).frames() == 24000,
                       "WAV24 readback");
            }
        for (Frame n : {1, 2, 3, 100}) {
            auto d = Document::from(44100, 1, std::vector<float>(n, .4));
            auto clip = exportClip(d, {0, n});
            auto v = clip.samples({0, clip.frames()});
            expect(v[0] == 0 && v[v.size() - 2] == 0, "short clip fades");
        }
        std::vector<float> v(96000);
        for (int i = 0; i < 96000; ++i)
            v[i] = sin(i * 2 * 3.141592653589793 * 30000 / 96000) * .5;
        auto clip = exportClip(Document::from(96000, 1, v), {0, 96000});
        auto out = clip.samples({2000, 46000});
        double power = 0;
        for (float x : out)
            power += x * x;
        expect(sqrt(power / out.size()) < .005, "resampling rejects alias frequency");
    });
#include "DeviceGainChecks.inc"
#include "KeyChecks.inc"
#include "ParallelChecks.inc"
#include "PitchChecks.inc"
#include "ReferenceToneChecks.inc"
    std::filesystem::remove_all(folder);
    std::cout << assertions << " assertions, " << failures << " failures\n";
    return failures ? 1 : 0;
}
