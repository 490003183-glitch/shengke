@implementation SKApp (PlaybackChecks)
- (void)runPlaybackChecks {
    int checks = 0;
    auto check = [&](bool pass, const char *name) {
        if (!pass) throw std::runtime_error(name);
        std::cout << "PASS " << ++checks << " " << name << std::endl;
    };
    auto pump = [](double seconds) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (end.timeIntervalSinceNow > 0)
            [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.003]];
    };
    try {
        [self stop];
        self.muted = NO;
        self.volume = 1;
        self.loop = NO;
        // Tap the actual player render output, before the muted hardware mixer.
        // Scheduled input and isPlaying alone cannot detect starvation.
        self.engine.mainMixerNode.outputVolume = 0;
        auto audio = Document::from(48000, 2, std::vector<float>(48000 * 2 * 8, .125f));
        editor.load(audio);
        [self refresh];
        [self command:@30];
        auto renderProbe = [&](const char *name, float expected) {
            auto captured = std::make_shared<std::vector<float>>(48000 * 5, -2.f);
            auto written = std::make_shared<std::atomic<size_t>>(0);
            [self.player installTapOnBus:0 bufferSize:512 format:nil
                block:^(AVAudioPCMBuffer *buffer, AVAudioTime *) {
                    size_t start = written->load();
                    size_t count = std::min<size_t>(buffer.frameLength, captured->size() - start);
                    std::copy_n(buffer.floatChannelData[0], count, captured->data() + start);
                    written->store(start + count);
                }];
            pump(.25);
            [NSThread sleepForTimeInterval:.45];
            pump(.25);
            [self.player removeTapOnBus:0];
            size_t n = written->load(), first = 0, last = n;
            while (first < n && std::abs((*captured)[first]) < .00001f) ++first;
            while (last > first && std::abs((*captured)[last - 1]) < .00001f) --last;
            size_t gaps = 0, run = 0, longest = 0;
            for (size_t i = first; i < last; ++i) {
                if (std::abs((*captured)[i] - expected) > 1e-5f) ++gaps;
                run = std::abs((*captured)[i]) < 1e-8 ? run + 1 : 0;
                longest = std::max(longest, run);
            }
            std::cout << "RENDER " << name << " frames=" << n << " span=" << last - first
                      << " changed=" << gaps << " longest_silence=" << longest << std::endl;
            check(last - first > 24000, "actual render captured across 450 ms UI stall");
            check(expected >= 0 ? gaps == 0 : longest < 16, name);
        };
        renderProbe("ordinary playback has no dropped/changed samples", .125f);
        auto token = generation;
        liveVolume->setCurve(AutomationCurve{-6, {}});
        pump(.15);
        renderProbe("live gain still reaches output while UI is blocked", .125f * std::pow(10., -6. / 20));
        check(generation == token && self.playing, "gain does not restart or stop transport");
        [self stop];

        // Same producer covers short loops and exact tails without zero padding.
        editor.state.selection = {0, 137};
        self.loop = YES;
        [self command:@30];
        renderProbe("137-frame loop has no periodic silence", .125f);
        [self stop];
        self.loop = NO;
        [self command:@30];
        check(playbackFeed && playbackFeed->takeStatus().samples.size() == 137 * 2,
              "137-frame final buffer contains exactly 137 frames");
        pump(.08);
        check(!self.playing, "short non-loop ends after draining final audio");

        // Branch playback uses the same queue, but an independent immutable source/graph.
        editor.load(audio);
        parallelSource = audio;
        parallelRange = {0, audio.frames()};
        branchStems = std::make_shared<BranchStems>();
        for (auto &stem : *branchStems) stem = audio.samples(parallelRange);
        branchGraph = BranchGraph();
        self.branchWorkspace = [NSView new];
        [self playFrom:0 range:parallelRange document:audio preview:YES pendingKeys:NO];
        renderProbe("branch mix continues through UI stall", .125f);
        token = generation;
        branchGraph.tracks[0].mute = true;
        branchGraph.tracks[1].mute = false;
        branchGraph.tracks[1].faderDB = -6;
        branchAudio->configure(branchGraph);
        pump(.15);
        renderProbe("branch Mute/fader update is smooth and keeps supplying audio", .125f * std::pow(10., -6. / 20));
        auto next = std::make_shared<BranchStems>(*branchStems);
        for (auto &v : (*next)[1]) v *= .5f;
        branchAudio->replace(next);
        pump(.15);
        renderProbe("replacement effect stems crossfade without stopping feed", .0625f * std::pow(10., -6. / 20));
        check(generation == token && self.playing, "branch changes preserve playback generation");
        [self stop];
        self.branchWorkspace = nil;
        branchStems.reset();

        std::vector<float> tone(48000 * 2 * 8);
        for (size_t i = 0; i < tone.size() / 2; ++i)
            tone[i * 2] = tone[i * 2 + 1] = .2 * std::sin(i * 577 * 2 * M_PI / 48000);
        auto music = Document::from(48000, 2, tone);
        music.keys.analysed = true;
        music.keys.regions = {{{0, music.frames()}, {0, false}, 1, true, 1, KeyTarget{-1, 2}}};
        editor.load(music);
        [self refresh];
        [self command:@30];
        for (int i = 0; i < 1000 && !keyPlaybackStarted; ++i) pump(.004);
        check(keyPlaybackStarted && keyStream, "pitch feed warms and starts off the main queue");
        renderProbe("pitch preview has no dropout across UI stall", -1);
        token = generation;
        [self command:@35];
        pump(.08);
        auto beforePause = self.playhead;
        pump(.12);
        check(self.paused && !self.player.isPlaying && self.playhead == beforePause,
              "pause freezes the producer-fed transport");
        [self command:@35];
        pump(.12);
        check(self.playing && generation == token && self.playhead > beforePause,
              "resume continues without replacing the stream");
        auto cancelled = keyPlaybackCancellation;
        [self stop];
        check(cancelled->load() && !playbackFeed && !keyStream,
              "stop drains cancelled worker before engine reuse");
        self.engine.mainMixerNode.outputVolume = 1;
        std::cout << "Playback checks passed: " << checks << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "FAIL playback: " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
