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
        check(self.playing && branchLivePlayback && branchStems, "audition uses aligned stems");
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
        b.fader.doubleValue = branchGainPosition(-6);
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
        branchMixer.configure(branchGraph, parallelSource.rate, true);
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
        std::cout << "BRANCH CONTROL CHECKS PASSED: " << checks << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "BRANCH CONTROL FAIL after " << checks << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
