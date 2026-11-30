group("configurable gain transition / rendering / undo", [&] {
    for (double rate : {44100., 48000., 96000.}) {
        auto d = Document::from(rate, 2, std::vector<float>(size_t(rate * 2), .5f));
        Range r{Frame(rate * .1), Frame(rate * .9)};
        for (double ms : {0., .1, 15., 100., 5000.}) {
            auto result = gain(d, r, -6, ms);
            auto samples = result.samples({0, result.frames()});
            expect(result.frames() == d.frames() && result.channels == 2,
                   "gain preserves format/duration");
            expect(samples[(r.begin - 1) * 2] == .5f && samples[r.end * 2] == .5f,
                   "gain leaves exterior samples exact");
            expect(samples[r.begin * 2] == (ms == 0 ? .5f * float(pow(10, -.3)) : .5f),
                   "gain edge obeys fade or explicit zero");
            Frame edge =
                std::min<Frame>(std::max<Frame>(1, llround(rate * ms / 1000)), (r.size() - 1) / 2);
            if (ms > 0) {
                double t = double(edge / 2) / edge;
                double expected =
                    .5 * (1 + (pow(10, -.3) - 1) * (.5 - .5 * cos(3.141592653589793 * t)));
                expect(abs(samples[(r.begin + edge / 2) * 2] - expected) < 1e-7,
                       "fade duration controls envelope midpoint");
                expect(samples[(r.begin + edge / 2) * 2] == samples[(r.end - 1 - edge / 2) * 2],
                       "both edges share duration");
            }
            auto pending = exportClip(d, r, -6, ms), applied = exportClip(result, r);
            expect(pending.samples({0, pending.frames()}) == applied.samples({0, applied.frames()}),
                   "pending drag exactly matches committed gain export");
            Editor e;
            e.load(d);
            e.select(r);
            e.gainFadeMS = ms;
            e.adjustGain(-6);
            e.flushGain();
            expect(e.state.audio.samples({0, d.frames()}) == samples,
                   "preview envelope and commit identical");
            auto file = folder / "gain-duration.wav";
            writeAudio(e.state.audio, file, Encoding::pcm(rate, 2, 32, true));
            expect(readAudio(file).samples({0, d.frames()}) == samples,
                   "custom gain saves and reads back exact float samples");
            e.undo();
            expect(!e.dirty() &&
                       e.state.audio.samples({0, d.frames()}) == d.samples({0, d.frames()}),
                   "one undo restores entire gain edit");
        }
    }
    for (Frame n : {1, 2, 3, 7, 100}) {
        auto d = Document::from(48000, 1, std::vector<float>(n, .5f));
        auto v = gain(d, {0, n}, 6, 5000).samples({0, n});
        expect(v.front() == .5f && v.back() == .5f, "short selection clamps long fade safely");
    }
    for (double ms : {-1., 5001., std::numeric_limits<double>::quiet_NaN()}) {
        bool refused = false;
        try {
            gain(signal(), {100, 2000}, -6, ms);
        } catch (...) {
            refused = true;
        }
        expect(refused, "reject invalid fade duration");
    }
});
group("audio device routing / physical channels / recording conversion", [] {
    std::vector<AudioDevice> devices{{11, "eight", "Eight channels", 8, 8},
                                     {12, "mono", "Mono", 1, 1}};
    auto in = resolveRoute({"eight", 2, 4, 7}, true, devices, 12);
    expect(in.device.id == 11 && in.map == std::vector<SInt32>({4, 7}),
           "input mapping uses chosen physical channels");
    auto out = resolveRoute({"eight", 2, 4, 7}, false, devices, 12);
    expect(out.map == std::vector<SInt32>({-1, -1, -1, -1, 0, -1, -1, 1}),
           "output leaves unselected hardware channels silent");
    auto mono = resolveRoute({}, false, devices, 12);
    expect(mono.channels == 1 && mono.map == std::vector<SInt32>({0}),
           "default mono device resolves automatically");
    expect(resolveRoute({}, true, devices, 11).device.id == 11, "empty UID follows default input");
    for (auto r :
         {AudioRoute{"missing", 2, 0, 1}, AudioRoute{"mono", 2, 0, 1}, AudioRoute{"eight", 2, 1, 1},
          AudioRoute{"eight", 2, 0, 8}, AudioRoute{"eight", 1, -1, 0}}) {
        bool refused = false;
        try {
            resolveRoute(r, true, devices, 11);
        } catch (...) {
            refused = true;
        }
        expect(refused, "missing device or invalid channels never silently falls back");
    }
    auto d = Document::from(48000, 2, {1, -1, .6f, .2f});
    auto down = matchRecordingChannels(d, 1);
    expect(down.frames() == 2 && down.samples({0, 2}) == std::vector<float>({0, .4f}),
           "stereo capture averages into mono document");
    auto up = matchRecordingChannels(down, 2);
    expect(up.samples({0, 2}) == std::vector<float>({0, 0, .4f, .4f}),
           "mono capture duplicates into stereo document");
});
