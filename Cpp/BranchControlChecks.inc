@implementation SKApp (BranchControlChecks)
- (void)runBranchControlChecks {
    int checks = 0;
    auto check = [&](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++checks << " " << name << std::endl;
    };
    auto pump = [] {
        NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny
                                        untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                           inMode:NSDefaultRunLoopMode
                                          dequeue:YES];
        if (e)
            [NSApp sendEvent:e];
    };
    auto wait = [&] {
        for (int i = 0; i < 5000 && self.branchBusy; ++i)
            pump();
        check(!self.branchBusy, "branch worker completed");
    };
    try {
        check(self.renderPath != nil, "isolated notes and settings");
        [self stop];
        self.muted = YES;
        editor.load(demo());
        [self select:{48000, 240000}];
        auto original = editor.state.audio;
        [self showParallel];
        [self.root layoutSubtreeIfNeeded];
        SKBranchTrack *a = (SKBranchTrack *)self.branchTracks[0];
        SKBranchTrack *b = (SKBranchTrack *)self.branchTracks[1];
        SKBranchWorkspace *workspace = (SKBranchWorkspace *)self.branchWorkspace;
        check(workspace.savePreset.enabled && workspace.loadPreset.enabled,
              "save and load branch preset entries visible");
        for (SKBranchTrack *row in self.branchTracks) {
            check(row.fader.enabled && row.fader.vertical &&
                      row.fader.frame.size.height > row.fader.frame.size.width &&
                      row.fader.doubleValue == .5,
                  "each track has centered vertical zero-dB fader");
            double middle = (18 + row.canvas.bounds.size.height - 26) / 2;
            check(std::abs([row.canvas yAt:0] - middle) < 1e-9 &&
                      std::abs([row.canvas valueAt:middle]) < 1e-9,
                  "zero-dB automation line centered with correct inverse mapping");
        }
        [self parallelAudition:nil];
        wait();
        check(self.playing && branchLivePlayback && branchAudio, "audition uses aligned stems");
        uint64_t playbackGeneration = generation;
        a.mute.state = NSControlStateValueOn;
        [a controlChanged:a.mute];
        check(self.playing && generation == playbackGeneration && self.previewing,
              "Mute preserves player generation and transport");
        auto silent =
            [self branchPlaybackSamples:{parallelRange.begin + 5000, parallelRange.begin + 7000}];
        check(std::all_of(silent.end() - 1000, silent.end(), [](float v) { return v == 0; }),
              "all muted routes reach true silence after smooth ramp");
        b.mute.state = NSControlStateValueOff;
        [b controlChanged:b.mute];
        b.solo.state = NSControlStateValueOn;
        [b controlChanged:b.solo];
        b.fader.doubleValue = faderPosition(-6);
        [b controlChanged:b.fader];
        check(self.playing && generation == playbackGeneration &&
                  std::abs(branchGraph.tracks[1].faderDB + 6) < 1e-8,
              "unmute, Solo and fader edit without stop or restart");
        [self branchTransport:35];
        b.mute.state = NSControlStateValueOn;
        [b controlChanged:b.mute];
        check(self.paused && generation == playbackGeneration, "mix edit preserves paused state");
        b.mute.state = NSControlStateValueOff;
        [b controlChanged:b.mute];
        [self branchTransport:35];
        [self stopParallel:nil];
        check(editor.state.audio.revision == original.revision,
              "audition and mix edits leave source unchanged");
        branchGraph.tracks[1].gain.points = {{0, -6}, {parallelRange.size() - 1, -3}};
        auto preset = branchPresetJSON(branchGraph, parallelRange.size(), parallelSource.rate);
        NSString *presetPath = [self.renderPath.stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"mix.skbranch"];
        NSData *data = [NSJSONSerialization dataWithJSONObject:preset options:0 error:nil];
        check([data writeToFile:presetPath options:NSDataWritingAtomic error:nil],
              "preset writes atomically");
        auto restored = branchPresetFromJSON(
            [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:presetPath]
                                            options:0
                                              error:nil],
            parallelRange.size());
        check(restored.tracks[1].faderDB == branchGraph.tracks[1].faderDB &&
                  restored.tracks[1].gain.points.empty(),
              "preset restores fader without automation");
        auto scaled = branchPresetFromJSON(preset, parallelRange.size() * 2);
        check(scaled.tracks[1].gain.points.empty(),
              "preset does not bring automation to another song");
        bool rejected = false;
        try {
            branchPresetFromJSON(@{@"format" : @"wrong"}, 100);
        } catch (...) {
            rejected = true;
        }
        check(rejected, "invalid preset rejected without replacing current graph");
        branchGraph = restored;
        auto expected = [self branchPlaybackSamples:parallelRange];
        [self parallelApplyAction:nil];
        wait();
        check(!self.branchWorkspace && editor.state.audio.samples({48000, 240000}) == expected,
              "static preview matches applied mix including 15-ms edges");
        check(editor.state.audio.frames() == original.frames() &&
                  editor.state.audio.samples({0, 48000}) == original.samples({0, 48000}) &&
                  editor.state.audio.samples({240000, original.frames()}) ==
                      original.samples({240000, original.frames()}),
              "application preserves duration and outside selection");
        auto final = editor.state.audio;
        [self command:@20];
        check(editor.state.audio.samples({0, original.frames()}) ==
                  original.samples({0, original.frames()}),
              "one undo restores original");
        [self command:@21];
        check(editor.state.audio.samples({0, original.frames()}) ==
                  final.samples({0, original.frames()}),
              "one redo restores branch mix");
        auto path =
            std::filesystem::path(str(self.renderPath)).parent_path() / "branch-controls.wav";
        writeAudio(final, path, Encoding::pcm(final.rate, final.channels, 32, true), nullptr, true);
        check(readAudio(path).samples({0, final.frames()}) == final.samples({0, final.frames()}),
              "applied mix saves and rereads as float WAV");
        [self showParallel];
        branchGraph = restored;
        for (SKBranchTrack *row in self.branchTracks)
            [row refresh];
        [self.root layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
        [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG
                                 properties:@{}] writeToFile:self.renderPath atomically:YES],
              "native three-fader screenshot");
        [self cancelParallel:nil];
        check(faderDBAtPosition(0) == branchSilenceDB && faderDBAtPosition(.5) == 0 &&
                  faderDBAtPosition(1) == 12 && faderDBAtPosition(.25) < -8 && faderDBAtPosition(.25) > -9,
              "fader has silence / useful lower travel / unity / +12 anchors");
        for (double db = -96; db <= 12; db += .125)
            if (std::abs(faderDBAtPosition(faderPosition(db)) - db) > 1e-8)
                throw std::runtime_error("fader round trip");
        restored.tracks[1].faderDB = 18; // upper range used by older presets
        auto oldPreset = branchPresetJSON(restored, 48000, 48000);
        check(branchPresetFromJSON(oldPreset, 48000).tracks[1].faderDB == 12,
              "older boosted faders recall within the new maximum");

        std::vector<float> wave(48000 * 2);
        for (size_t i = 0; i < wave.size() / 2; ++i) {
            wave[i * 2] = float(1.4 * std::sin(2 * M_PI * i * 997 / 48000.));
            wave[i * 2 + 1] = wave[i * 2] * .75f;
        }
        auto longSong = Document::from(48000, 2, wave);
        auto oneSecond = longSong.pieces;
        for (int i = 1; i < 360; ++i)
            longSong.pieces.insert(longSong.pieces.end(), oneSecond.begin(), oneSecond.end());
        editor.load(longSong);
        [self showParallel];
        self.muted = NO; self.volume = 1;
        self.engine.mainMixerNode.outputVolume = 0;
        HostedEffect limiter;
        limiter.format = "AU"; limiter.identifier = "aufx/lmtr/appl";
        bool proL = [[NSFileManager defaultManager] fileExistsAtPath:
            @"/Library/Audio/Plug-Ins/Components/FabFilter Pro-L 2.component"];
        if (proL) limiter.identifier = "aumf/FL2p/FabF";
        branchGraph.tracks[1].effects = {limiter};
        auto onset = [&](const char *name, double budget) {
            auto first = std::make_shared<std::atomic<double>>(0.);
            [self.player installTapOnBus:0 bufferSize:128 format:nil
                block:^(AVAudioPCMBuffer *buf, AVAudioTime *) {
                    if (first->load()) return;
                    for (UInt32 i = 0; i < buf.frameLength; ++i)
                        if (std::abs(buf.floatChannelData[0][i]) > .005f) {
                            first->store(NSProcessInfo.processInfo.systemUptime); break;
                        }
                }];
            double start = NSProcessInfo.processInfo.systemUptime;
            [self branchTransport:30];
            while (!first->load() && NSProcessInfo.processInfo.systemUptime - start < budget)
                pump();
            [self.player removeTapOnBus:0];
            double ms = (first->load() - start) * 1000;
            std::cout << "ONSET " << name << " plugin=" << limiter.identifier << " ms=" << ms
                      << " status=" << str(self.status) << std::endl;
            check(ms >= 0 && ms < budget * 1000, name);
        };
        onset("muted limiter, cold, six-minute file", 1.5);
        auto longestSilence = std::make_shared<std::atomic<int>>(0);
        auto silentRun = std::make_shared<std::atomic<int>>(0);
        auto samplesSeen = std::make_shared<std::atomic<int>>(0);
        [self.player installTapOnBus:0 bufferSize:512 format:nil block:^(AVAudioPCMBuffer *buf, AVAudioTime *) {
            int run = silentRun->load(), longest = longestSilence->load();
            for (UInt32 i = 0; i < buf.frameLength; ++i) {
                run = std::abs(buf.floatChannelData[0][i]) < .00001f ? run + 1 : 0;
                longest = std::max(longest, run);
            }
            silentRun->store(run); longestSilence->store(longest); samplesSeen->fetch_add(buf.frameLength);
        }];
        auto generationBeforeUnmute = generation;
        branchGraph.tracks[1].mute = false;
        [self branchChanged];
        [NSThread sleepForTimeInterval:.45];
        [self.player removeTapOnBus:0];
        check(samplesSeen->load() > 8192 && longestSilence->load() < 16 && generationBeforeUnmute == generation,
              "unmuting a live limiter keeps output continuous across a busy UI");
        [self stopParallel:nil];
        branchCursor = 180 * 48000;
        branchGraph.tracks[0].mute = true;
        branchGraph.tracks[1].mute = false;
        onset("audible limiter, cold locate at three minutes", 3);
        auto token = generation;
        branchGraph.tracks[1].effects[0].bypass = true;
        [self branchEffectsChanged];
        branchGraph.tracks[1].effects[0].bypass = false;
        [self branchEffectsChanged];
        check(generation == token && self.playing, "bypass and rebuild keep the same transport");
        auto valid = branchGraph.tracks[1].effects[0];
        branchGraph.tracks[1].effects[0].identifier = "aufx/xxxx/xxxx";
        [self branchEffectsChanged];
        double deadline = NSProcessInfo.processInfo.systemUptime + 3;
        while (![self.parallelStatus.stringValue containsString:@"更新失败"] &&
               NSProcessInfo.processInfo.systemUptime < deadline) pump();
        check(self.playing && generation == token && [self.parallelStatus.stringValue containsString:@"更新失败"],
              "failed replacement reports the error while keeping the existing audition running");
        branchGraph.tracks[1].effects[0] = valid;
        [self branchEffectsChanged];
        [self stopParallel:nil];
        onset("audible limiter, replay", 2);
        [self cancelParallel:nil];
        auto doc = Document::from(48000, 2, wave);
        Range whole{0, doc.frames()};
        BranchGraph graph;
        graph.tracks[0].mute = true; graph.tracks[1].mute = false;
        std::vector<HostedEffect> limiterFormats{limiter};
        NSString *vstPath = @"/Library/Audio/Plug-Ins/VST3/FabFilter Pro-L 2.vst3";
        if ([[NSFileManager defaultManager] fileExistsAtPath:vstPath]) {
            HostedEffect vst;
            vst.format = "VST3"; vst.path = str(vstPath);
            NSArray *ids = pluginJob(@{@"operation": @"inspect", @"rate": @48000, @"channels": @2,
                @"effect": effectJSON(vst)}).metadata[@"effects"];
            if (![ids count]) throw std::runtime_error("VST3 limiter not found");
            limiterFormats.push_back(effectFromJSON([ids firstObject]));
        }
        for (const auto &format : limiterFormats) {
            graph.tracks[1].effects = {format, format};
            auto tracks = preparePreview(doc, whole, 0, graph, {});
            BranchPlayback streamed(doc, whole, tracks, graph, std::make_shared<std::atomic<bool>>(false));
            std::vector<float> rendered;
            std::array<float, 3> peaks{};
            for (Frame f = 0; f < whole.end; f += 511) {
                auto samples = streamed.read({f, std::min(whole.end, f + 511)}, peaks);
                rendered.insert(rendered.end(), samples.begin(), samples.end());
            }
            auto offline = pluginJob(@{@"operation": @"render", @"rate": @48000, @"channels": @2,
                @"frames": @(whole.size()), @"graph": graphJSON(graph)}, wave).audio;
            double error = 0, difference = 0;
            for (size_t i = 0; i < wave.size(); ++i) {
                error = std::max(error, double(std::abs(offline[i] - rendered.at(i))));
                difference = std::max(difference, double(std::abs(wave[i] - rendered[i])));
            }
            std::cout << "PARITY two limiters format=" << format.format << " frames=" << whole.size() << " max_error=" << error
                      << " wet_dry_difference=" << difference << std::endl;
            check(rendered.size() == wave.size() && error < .0001 && difference > .05,
                  "two lookahead inserts align with offline audio including startup and tail");
        }
        std::cout << "BRANCH CONTROL CHECKS PASSED: " << checks << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "BRANCH CONTROL FAIL after " << checks << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
