group("parallel compression / linear blend / compensation / smoothing / workflow parameters", [&] {
    ParallelSettings s;
    s.compressor = {-24, 4, .1, 120, 0, 0};
    s.mix = 1;
    expect(std::abs(compressionReduction(-8, CompressorSettings{-20, 4, 10, 100, 0, 0}) - 9) <
               1e-12,
           "4:1 static compression curve");
    expect(compressionReduction(-40, s.compressor) == 0, "below threshold remains uncompressed");
    auto knee = s.compressor;
    knee.kneeDB = 6;
    expect(std::abs(compressionReduction(-27, knee)) < 1e-12 &&
               std::abs(compressionReduction(-21, knee) - 2.25) < 1e-12,
           "soft knee joins both segments continuously");
    for (double rate : {44100., 48000., 96000.})
        for (int channels : {1, 2}) {
            std::vector<float> values(size_t(rate * 2) * channels, .5f);
            if (channels == 2)
                for (size_t i = 1; i < values.size(); i += 2)
                    values[i] = -.25f;
            auto d = Document::from(rate, channels, values);
            Range all{0, d.frames()};
            d.markers = {{100, "keep"}};
            d.keys.analysed = true;
            d.keys.regions = {{{0, d.frames()}, {9, true}, 1, true, 18001}};
            auto wetDoc = parallelProcess(d, all, s);
            auto w = wetDoc.samples(all);
            double expected =
                .5 * std::pow(10., -compressionReduction(20 * std::log10(.5), s.compressor) / 20);
            expect(std::abs(w[size_t(rate) * channels] - expected) < 1e-6,
                   "steady compressed level matches measured curve");
            expect(std::abs(w[0] - expected) < 1e-5,
                   "lookahead warms the detector before the first audible sample");
            expect(wetDoc.frames() == d.frames() && wetDoc.rate == rate &&
                       wetDoc.channels == channels,
                   "compression keeps frames rate and channel count");
            expect(wetDoc.markers[0].frame == 100 && wetDoc.keys.regions[0].confirmed &&
                       wetDoc.keys.regions[0].key == MusicalKey{9, true},
                   "compression preserves markers and confirmed keys");
            auto mix = s;
            mix.mix = .5;
            auto mixed = parallelProcess(d, all, mix);
            auto m = mixed.samples(all);
            double blendError = 0, stereoError = 0;
            for (size_t i = 0; i < m.size(); ++i)
                blendError = std::max(blendError, std::abs(double(m[i]) - (values[i] + w[i]) * .5));
            if (channels == 2)
                for (size_t i = 0; i < w.size(); i += 2)
                    stereoError = std::max(stereoError, std::abs(double(w[i + 1]) + .5 * w[i]));
            expect(blendError < 1e-7, "50 percent is exactly half dry plus half wet");
            expect(stereoError < 1e-7,
                   "stereo-linked compression preserves channel amplitude and phase");
            mix.mix = 0;
            expect(parallelProcess(d, all, mix).revision == d.revision,
                   "zero mix at unity output is exact no-op");
            mix.outputDB = 6;
            auto louder = parallelProcess(d, all, mix).samples(all);
            expect(std::abs(louder[size_t(rate) * channels] / .5 - std::pow(10., .3)) < 1e-6,
                   "output gain acts independently after dry wet mix");
            ParallelProcessor preview(d, all, s);
            expect(preview.latencyFrames() == llround(rate * .003),
                   "reported lookahead latency is compensated");
            std::vector<float> streamed;
            while (preview.position() < all.end) {
                auto block = preview.render(797);
                streamed.insert(streamed.end(), block.samples.begin(), block.samples.end());
            }
            expect(streamed == w,
                   "streaming preview and offline apply are sample-identical across block sizes");
            Editor edit;
            edit.load(d);
            edit.commit(wetDoc, all, "parallel");
            edit.undo();
            expect(edit.state.audio.samples(all) == values && !edit.dirty(),
                   "one undo restores original audio");
            edit.redo();
            expect(edit.state.audio.samples(all) == w, "redo restores all branch processing");
            auto path = folder / ("parallel-" + std::to_string(int(rate)) + "-" +
                                  std::to_string(channels) + ".wav");
            writeAudio(wetDoc, path, Encoding::pcm(rate, channels, 24));
            auto read = readAudio(path);
            auto decoded = read.samples(all);
            double error = 0;
            for (size_t i = 0; i < w.size(); ++i)
                error = std::max(error, std::abs(double(w[i]) - decoded[i]));
            expect(read.frames() == wetDoc.frames() && error < 3e-7,
                   "compressed WAV24 saves and reads back");
        }
    auto d = signal(48000, 2, 96000);
    Range selection{20000, 70000};
    auto rendered = parallelProcess(d, selection, s);
    auto original = d.samples({0, d.frames()}), processed = rendered.samples({0, d.frames()});
    expect(rendered.samples({0, selection.begin}) == d.samples({0, selection.begin}) &&
               rendered.samples({selection.end, d.frames()}) ==
                   d.samples({selection.end, d.frames()}),
           "samples outside selection are unchanged");
    expect(processed[size_t(selection.begin) * 2] == original[size_t(selection.begin) * 2] &&
               processed[size_t(selection.end - 1) * 2] == original[size_t(selection.end - 1) * 2],
           "15 ms internal edge endpoints remain exact");
    ParallelProcessor selectedPreview(d, selection, s);
    std::vector<float> selected;
    while (selectedPreview.position() < selection.end) {
        auto block = selectedPreview.render(512);
        selected.insert(selected.end(), block.samples.begin(), block.samples.end());
    }
    expect(selected == rendered.samples(selection),
           "selection preview uses the same context and 15 ms edges as apply");
    std::vector<float> impulse(4000);
    impulse[300] = .5f;
    impulse[3999] = .3f;
    auto impulses = Document::from(48000, 1, impulse);
    auto passthrough = s;
    passthrough.compressor.thresholdDB = 0;
    passthrough.mix = .5;
    expect(parallelProcess(impulses, {0, 4000}, passthrough).samples({0, 4000}) == impulse,
           "lookahead causes no phase shift, comb filtering or tail loss when A and B match");
    std::vector<float> dc(96000, .5f);
    auto steady = Document::from(48000, 1, dc);
    ParallelProcessor live(steady, {0, 96000}, s, ParallelAudition::Dry);
    live.render(48000);
    live.set(s, ParallelAudition::Wet);
    auto transition = live.render(2000).samples;
    double jump = 0, last = .5;
    for (float x : transition) {
        jump = std::max(jump, std::abs(double(x) - last));
        last = x;
    }
    expect(jump < .001 && transition.back() < .2,
           "live A to B switching ramps smoothly over 20 ms");
    auto changed = s;
    changed.compressor.thresholdDB = 0;
    changed.outputDB = 6;
    live.set(changed, ParallelAudition::Mix);
    transition = live.render(6000).samples;
    jump = 0;
    for (float x : transition) {
        jump = std::max(jump, std::abs(double(x) - last));
        last = x;
    }
    expect(jump < .003, "compressor and output parameter changes avoid instantaneous gain steps");
    for (Frame n : {1, 2, 17, 143, 145, 8193}) {
        auto tiny = silence(48000, 2, n);
        auto result = parallelProcess(tiny, {0, n}, s);
        auto data = result.samples({0, n});
        expect(result.frames() == n &&
                   std::all_of(data.begin(), data.end(), [](float x) { return x == 0; }),
               "silence and sub-lookahead clips retain exact length");
    }
    auto preset = encodeParallel(s);
    auto restored = decodeParallel(preset);
    expect(encodeParallel(restored) == preset,
           "complete versioned parameters round trip independently of audio");
    for (int invalid = 0; invalid < 6; ++invalid) {
        auto broken = s;
        if (invalid == 0)
            broken.mix = 1.1;
        if (invalid == 1)
            broken.outputDB = NAN;
        if (invalid == 2)
            broken.compressor.attackMS = 0;
        if (invalid == 3)
            broken.compressor.ratio = .5;
        if (invalid == 4)
            broken.effect = "future-effect";
        if (invalid == 5)
            broken.compressor.releaseMS = INFINITY;
        bool rejected = false;
        try {
            (void)parallelProcess(d, selection, broken);
        } catch (...) {
            rejected = true;
        }
        expect(rejected, "invalid processing parameters are rejected");
    }
    bool rejected = false;
    preset["schema"] = "2";
    try {
        (void)decodeParallel(preset);
    } catch (...) {
        rejected = true;
    }
    expect(rejected, "unknown workflow schema is rejected");
    double progress = 0;
    rejected = false;
    try {
        (void)parallelProcess(
            d, {0, d.frames()}, s, [&] { return progress > .2; }, [&](double p) { progress = p; });
    } catch (...) {
        rejected = true;
    }
    expect(rejected && d.samples({0, d.frames()}) == original,
           "cancel during render leaves original audio intact");
});
