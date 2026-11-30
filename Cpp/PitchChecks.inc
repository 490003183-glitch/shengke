// Included by the core checks: observable audio behavior, rather than library internals.
group("Signalsmith pitch / frequency / duration / stereo / selection / undo", [&] {
    auto frequency = [](const Document &d, int channel) {
        auto v = d.samples({Frame(d.rate * .3), Frame(d.rate * 1.7)});
        size_t n = 1, log2n = 0;
        while (n * 2 <= v.size() / d.channels) {
            n *= 2;
            ++log2n;
        }
        std::vector<float> window(n), real(n / 2), imag(n / 2);
        for (size_t i = 0; i < n; ++i)
            window[i] = v[i * d.channels + channel] *
                        float(.5 - .5 * std::cos(2 * 3.141592653589793 * i / (n - 1)));
        DSPSplitComplex spectrum{real.data(), imag.data()};
        FFTSetup setup = vDSP_create_fftsetup(log2n, kFFTRadix2);
        vDSP_ctoz(reinterpret_cast<const DSPComplex *>(window.data()), 2, &spectrum, 1, n / 2);
        vDSP_fft_zrip(setup, &spectrum, 1, log2n, FFT_FORWARD);
        vDSP_destroy_fftsetup(setup);
        auto magnitude = [&](size_t i) { return std::hypot(double(real[i]), double(imag[i])); };
        size_t peak = 2;
        for (size_t i = 3; i + 1 < n / 2; ++i)
            if (magnitude(i) > magnitude(peak))
                peak = i;
        double a = std::log(magnitude(peak - 1)), b = std::log(magnitude(peak)),
               c = std::log(magnitude(peak + 1));
        double offset = .5 * (a - c) / (a - 2 * b + c);
        return (peak + offset) * d.rate / n;
    };
    for (double rate : {44100., 48000., 96000.}) {
        auto d = signal(rate, 2, Frame(rate * 2));
        d.markers = {{100, "start"}, {Frame(rate), "middle"}, {d.frames(), "end"}};
        for (double shift : {-24., -12., -2., .5, 7., 12., 24.}) {
            auto result = transpose(d, {0, d.frames()}, shift);
            expect(result.frames() == d.frames() && result.rate == rate && result.channels == 2,
                   "pitch preserves frames, sample rate and channels");
            double expected = 440 * std::pow(2., shift / 12.);
            std::cout << "PITCH rate=" << rate << " semitones=" << shift << " expected=" << expected
                      << " measured=" << frequency(result, 0) << "\n";
            expect(std::abs(frequency(result, 0) - expected) < expected * .002,
                   "pitch frequency within 0.2 percent");
            auto v = result.samples({Frame(rate * .3), Frame(rate * 1.7)});
            float stereoError = 0;
            double power = 0;
            for (size_t i = 0; i < v.size(); i += 2) {
                stereoError = std::max(stereoError, std::abs(v[i + 1] - .5f * v[i]));
                power += v[i] * v[i];
            }
            expect(stereoError < .002, "linked stereo relative gain and phase");
            expect(std::sqrt(power / (v.size() / 2)) > .3 &&
                       std::sqrt(power / (v.size() / 2)) < .52,
                   "steady sine amplitude retained");
            expect(result.markers.size() == 3 && result.markers[1].frame == Frame(rate),
                   "pitch retains internal and end markers");
        }
        expect(transpose(d, {0, d.frames()}, 0).revision == d.revision, "zero pitch exact no-op");
        Range r{Frame(rate / 4), Frame(rate * 1.75)};
        auto shifted = transpose(d, r, 5);
        expect(shifted.samples({0, r.begin}) == d.samples({0, r.begin}) &&
                   shifted.samples({r.end, d.frames()}) == d.samples({r.end, d.frames()}),
               "outside pitch selection remains bit-exact");
        expect(shifted.samples({r.begin, r.begin + 1}) == d.samples({r.begin, r.begin + 1}) &&
                   shifted.samples({r.end - 1, r.end}) == d.samples({r.end - 1, r.end}),
               "pitch crossfade joins dry endpoints");
        Editor e;
        e.load(d);
        e.select(r);
        e.commit(shifted, r, "转调");
        e.undo();
        expect(e.state.audio.revision == d.revision && !e.dirty() &&
                   e.state.selection.begin == r.begin && e.state.selection.end == r.end,
               "one undo restores pitch and selection");
        e.redo();
        expect(e.state.audio.samples(r) == shifted.samples(r), "pitch redo exact");
        auto path = folder / ("pitch-" + std::to_string(int(rate)) + ".wav");
        writeAudio(shifted, path, Encoding::pcm(rate, 2));
        auto read = readAudio(path);
        expect(read.frames() == d.frames() && read.rate == rate && read.channels == 2,
               "shifted WAV24 save/readback format");
    }
    for (Frame count : {1, 2, 16, 200, 4095, 4096, 4097}) {
        auto d = signal(48000, 1, count);
        auto result = transpose(d, {0, count}, -7);
        auto v = result.samples({0, count});
        expect(result.frames() == count &&
                   std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); }),
               "short and partial blocks remain finite and same length");
    }
    auto quiet = transpose(silence(48000, 2, 48000), {0, 48000}, 12);
    auto q = quiet.samples({0, quiet.frames()});
    expect(std::all_of(q.begin(), q.end(), [](float x) { return std::abs(x) < 1e-8; }),
           "silence stays silent");
    auto stereo = signal(48000, 2, 96000).samples({0, 96000});
    for (int i = 0; i < 96000; ++i)
        stereo[i * 2 + 1] = .3f * std::sin(i * 2 * 3.141592653589793 * 660 / 48000);
    auto distinct = transpose(Document::from(48000, 2, stereo), {0, 96000}, 7);
    expect(std::abs(frequency(distinct, 0) / (440 * std::pow(2., 7. / 12)) - 1) < .003 &&
               std::abs(frequency(distinct, 1) / (660 * std::pow(2., 7. / 12)) - 1) < .003,
           "different stereo pitches remain separate");
    for (int i = 0; i < 96000; ++i)
        stereo[i * 2 + 1] = 0;
    auto oneSided = transpose(Document::from(48000, 2, stereo), {0, 96000}, -12);
    auto silentChannel = oneSided.peak({0, 96000}, 1);
    expect(std::abs(silentChannel.low) < 1e-7 && std::abs(silentChannel.high) < 1e-7,
           "pitch does not leak into silent channel");
    auto previewSource = signal(48000, 1, 192000);
    auto full = transpose(previewSource, {24000, 168000}, 2);
    auto preview = transpose(previewSource, {24000, 76800}, 2);
    expect(full.samples({24000, 72000}) == preview.samples({24000, 72000}),
           "preview prefix matches applied pitch exactly");
    auto d = signal(48000, 2, 48000);
    for (double bad : {-25., 25., double(INFINITY), double(NAN)}) {
        bool rejected = false;
        try {
            (void)transpose(d, {0, d.frames()}, bad);
        } catch (...) {
            rejected = true;
        }
        expect(rejected, "invalid pitch rejected");
    }
    bool cancelled = false;
    try {
        (void)transpose(d, {0, d.frames()}, 5, [] { return true; });
    } catch (...) {
        cancelled = true;
    }
    expect(cancelled && d.frames() == 48000, "cancelled pitch leaves original intact");
    // A shifted tone burst must keep its position, including after a partial last block.
    std::vector<float> burst(96000);
    for (int i = 24000; i < 72000; ++i)
        burst[i] = .5f * std::sin(i * 2 * 3.141592653589793 * 440 / 48000);
    auto b = transpose(Document::from(48000, 1, burst), {0, 96000}, 7).samples({0, 96000});
    auto energy = [&](int from, int to) {
        double e = 0;
        for (int i = from; i < to; ++i)
            e += b[i] * b[i];
        return e / (to - from);
    };
    expect(energy(0, 16000) < 1e-6 && energy(80000, 96000) < 1e-6 && energy(30000, 66000) > .08,
           "latency compensated burst position and tail");
});
