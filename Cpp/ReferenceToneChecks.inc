group("reference keyboard pitch / envelopes / mute / default Key window", [&] {
    expect(KeyParameters{}.windowSeconds == 15 && KeyParameters{}.minimumSeconds == 4,
           "new Key analysis defaults to 15 seconds without changing minimum segment");
    expect(ReferenceTone::frequency(9) == 440, "A4 reference is exactly 440 Hz");
    for (double rate : {44100., 48000., 96000.}) {
        for (int note = 0; note < 12; ++note) {
            ReferenceTone tone(rate);
            std::vector<float> v(size_t(rate), 1.f);
            tone.press(note);
            tone.render(v.data(), uint32_t(v.size()));
            double first = -1, last = 0;
            int crossings = 0;
            for (size_t i = size_t(rate * .1) + 1; i < v.size(); ++i)
                if (v[i - 1] <= 0 && v[i] > 0) {
                    double at = double(i - 1) - v[i - 1] / double(v[i] - v[i - 1]);
                    if (first < 0)
                        first = at;
                    last = at;
                    ++crossings;
                }
            double measured = (crossings - 1) * rate / (last - first);
            expect(std::abs(measured - ReferenceTone::frequency(note)) < .001,
                   "all 12 rendered notes match equal temperament at each rate");
            float peak = 0, jump = 0;
            for (size_t i = 1; i < v.size(); ++i) {
                peak = std::max(peak, std::abs(v[i]));
                jump = std::max(jump, std::abs(v[i] - v[i - 1]));
            }
            expect(v[0] == 0 && peak > .119 && peak <= .12001 && jump < .01,
                   "reference tone starts smoothly at bounded level");
            float before = v.back();
            tone.release();
            tone.render(v.data(), uint32_t(v.size()));
            expect(std::abs(v[0] - before) < .01 &&
                       std::all_of(v.begin() + size_t(rate * .013), v.end(),
                                   [](float x) { return x == 0; }),
                   "mouse release fades to exact silence within 12 ms");
        }
        ReferenceTone tone(rate);
        tone.press(0);
        std::vector<float> block(2048);
        tone.render(block.data(), uint32_t(block.size()));
        float before = block.back();
        tone.press(11);
        tone.render(block.data(), uint32_t(block.size()));
        expect(std::abs(block[0] - before) < .02,
               "dragging across notes preserves smooth boundary");
        tone.level(0);
        tone.render(block.data(), uint32_t(block.size()));
        expect(std::all_of(block.begin() + 600, block.end(), [](float x) { return x == 0; }),
               "monitor mute reaches silence");
        tone.level(1);
        tone.press(99);
        tone.render(block.data(), uint32_t(block.size()));
        expect(tone.note() == -1 && block.back() == 0,
               "invalid key releases rather than indexing outside octave");
    }
});
