group("QM Key / major-minor notation / seconds / regions / confirmation / pitch plans", [&] {
    expect(keyName({0, false}) == "C major" && numberedKey({0, false}) == "1=C",
           "C major numbered notation");
    expect(keyName({9, true}) == "A minor" && numberedKey({9, true}) == "1=C",
           "A minor uses relative major for one");
    expect(numberedKey({6, true}) == "1=A" && numberedKey({9, false}) == "1=A",
           "F sharp minor and A major share the single-line numbered signature");
    expect(numberedKey({-1, false}) == "1=?", "unknown signature stays unknown");
    for (bool minor : {false, true})
        for (int tonic = 0; tonic < 12; ++tonic) {
            expect(parseKey(keyName({tonic, minor})) == MusicalKey{tonic, minor},
                   "24 key names round trip");
            const char *signatures[] = {"1=C",  "1=Db", "1=D",  "1=Eb", "1=E",  "1=F",
                                        "1=F#", "1=G",  "1=Ab", "1=A",  "1=Bb", "1=B"};
            expect(numberedKey({tonic, minor}) == signatures[(tonic + (minor ? 3 : 0)) % 12],
                   "all major and relative-minor signatures use only one label");
        }
    expect(parseKey("Db major") == MusicalKey{1, false} && parseKey("F#m") == MusicalKey{6, true},
           "enharmonic and minor input");
    expect(keyShift({0, false}, {2, false}) == 2 && keyShift({9, true}, {6, true}) == -3,
           "target-key semitone calculation");
    bool rejected = false;
    try {
        (void)keyShift({0, false}, {9, true});
    } catch (...) {
        rejected = true;
    }
    expect(rejected, "pitch cannot silently change major to minor");
    for (auto p :
         {KeyParameters{0, 4}, KeyParameters{61, 4}, KeyParameters{8, -1}, KeyParameters{NAN, 4}}) {
        rejected = false;
        try {
            validateKeyParameters(p);
        } catch (...) {
            rejected = true;
        }
        expect(rejected, "invalid analysis seconds rejected");
    }
    auto checkMap = [&](const Document &d, const KeyMap &m) {
        Frame at = 0;
        for (auto &r : m.regions) {
            expect(r.range.begin == at && r.range.end > at,
                   "key regions cover audio without overlap or gaps");
            at = r.range.end;
        }
        expect(at == d.frames(), "key coverage reaches final sample");
    };
    auto quiet = silence(44100, 1, 44100 * 3);
    auto qm = analyseKeys(quiet, {3, 1});
    checkMap(quiet, qm);
    expect(qm.regions.size() == 1 && !qm.regions[0].key.known(),
           "QM silence never presented as C major");
    auto shortAudio = keyFixture({0, false}, 48000, 2, .1);
    auto shortMap = analyseKeys(shortAudio, {8, 4});
    checkMap(shortAudio, shortMap);
    expect(shortMap.regions[0].confidence <= .25, "short audio flagged uncertain");
    int correct = 0, total = 0;
    for (bool minor : {false, true})
        for (int tonic = 0; tonic < 12; ++tonic) {
            auto d = keyFixture({tonic, minor});
            double last = 0;
            auto map = analyseKeys(d, {8, 3}, [&](double p) {
                expect(p >= last && p <= 1, "analysis progress monotonic");
                last = p;
            });
            checkMap(d, map);
            auto found = dominantKey(map, {0, d.frames()});
            correct += found == MusicalKey{tonic, minor};
            ++total;
            std::cout << "QM_FIXTURE expected=" << keyName({tonic, minor})
                      << " detected=" << keyName(found) << " regions=" << map.regions.size()
                      << "\n";
            expect(last == 1, "analysis reaches 100 percent");
        }
    std::cout << "QM_SYNTHETIC_CADENCES " << correct << "/" << total
              << " (not real-song accuracy)\n";
    // Signal-based evaluation is reported, not disguised as a universal accuracy assertion.
    auto d = keyFixture({0, false}, 48000, 2, 8);
    auto automatic = analyseKeys(d, {3, 1});
    checkMap(d, automatic);
    d.keys = automatic;
    auto id = d.keys.regions.front().id;
    Range manual{48000, 144000};
    confirmKeyRegion(d, id, {9, true}, manual);
    auto merged = preserveConfirmed(analyseKeys(d, {6, 2}), d.keys, d.frames());
    checkMap(d, merged);
    auto fixed = std::find_if(merged.regions.begin(), merged.regions.end(),
                              [&](auto &r) { return r.id == id; });
    expect(fixed != merged.regions.end() && fixed->confirmed && fixed->key == MusicalKey{9, true} &&
               fixed->range.begin == manual.begin && fixed->range.end == manual.end,
           "reanalyze retains confirmed key and exact boundaries");
    auto cropped = d.crop({24000, 240000});
    checkMap(cropped, cropped.keys);
    auto removed = erase(d, {160000, 240000}).audio;
    checkMap(removed, removed.keys);
    auto gained = gain(d, {0, d.frames()}, -3);
    expect(gained.keys.regions.size() == d.keys.regions.size() &&
               gained.keys.regions[1].confirmed == d.keys.regions[1].confirmed,
           "gain preserves key confirmations");
    auto audio = signal(48000, 2, 96000);
    audio.keys.analysed = true;
    audio.keys.regions = {{{0, 48000}, {0, false}, 1, true, 500},
                          {{48000, 96000}, {7, false}, 1, true, 501}};
    auto uniform = transposePlan(audio, uniformKeyPlan({0, 96000}, {0, false}, {2, false}));
    expect(uniform.keys.regions[0].key == MusicalKey{2, false} &&
               uniform.keys.regions[1].key == MusicalKey{9, false},
           "whole-song transposition preserves modulation relationships");
    auto plan = normalizeKeyPlan(audio, {0, 96000}, {2, false});
    expect(plan.size() == 2 && plan[0].semitones == 2 && plan[1].semitones == -5,
           "separate normalization computes per-region shifts");
    auto normalized = transposePlan(audio, plan);
    checkMap(normalized, normalized.keys);
    expect(normalized.frames() == audio.frames() &&
               normalized.keys.regions[0].key == MusicalKey{2, false} &&
               normalized.keys.regions[1].key == MusicalKey{2, false},
           "normalized segments preserve duration and target labels");
    for (size_t part = 0; part < plan.size(); ++part) {
        auto values =
            normalized.samples({Frame((part + .3) * audio.rate), Frame((part + .7) * audio.rate)});
        std::vector<double> crossings;
        for (size_t i = audio.channels; i < values.size(); i += audio.channels)
            if (values[i - audio.channels] < 0 && values[i] >= 0)
                crossings.push_back(double(i / audio.channels) - 1 -
                                    values[i - audio.channels] /
                                        (values[i] - values[i - audio.channels]));
        double measured =
            (crossings.size() - 1) * audio.rate / (crossings.back() - crossings.front());
        double expected = 440 * std::pow(2., plan[part].semitones / 12.);
        expect(std::abs(measured / expected - 1) < .003,
               "each normalized region contains the actual expected shifted audio");
    }
    auto preview = transposePlan(audio, plan, {}, 72000);
    expect(preview.samples({0, 67200}) == normalized.samples({0, 67200}),
           "multi-region preview prefix matches final apply");
    Editor e;
    e.load(audio);
    e.commit(normalized, {0, 96000}, "execute pitch");
    e.undo();
    expect(e.state.audio.revision == audio.revision &&
               e.state.audio.keys.regions[1].key == MusicalKey{7, false} && !e.dirty(),
           "single undo restores audio and key regions");
    auto quarterTone = transposePlan(audio, {{{0, 48000}, .5}});
    expect(!quarterTone.keys.regions[0].key.known() && quarterTone.keys.stale,
           "fractional pitch avoids false twelve-tone key label");
    audio.keys.regions[1].confirmed = false;
    rejected = false;
    try {
        (void)normalizeKeyPlan(audio, {0, 96000}, {2, false});
    } catch (...) {
        rejected = true;
    }
    expect(rejected, "unconfirmed regions cannot be silently normalized");
    audio.keys.regions[1].confirmed = true;
    audio.keys.regions[1].key = {9, true};
    rejected = false;
    try {
        (void)normalizeKeyPlan(audio, {0, 96000}, {2, false});
    } catch (...) {
        rejected = true;
    }
    expect(rejected, "mixed major-minor normalization is rejected");
    rejected = false;
    try {
        (void)analyseKeys(d, {8, 4}, {}, [] { return true; });
    } catch (...) {
        rejected = true;
    }
    expect(rejected, "analysis cancellation leaves source untouched");
});
