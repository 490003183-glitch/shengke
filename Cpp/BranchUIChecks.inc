@interface SKSelectionMenuProbe : SKWave
@property NSMenu *observedMenu;
@end
@implementation SKSelectionMenuProbe
- (NSMenu *)selectionMenu {
    self.observedMenu = [super selectionMenu];
    return self.observedMenu;
}
@end
@implementation SKApp (BranchChecks)
- (void)runBranchWorkspaceChecks {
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
        check(!self.branchBusy, "isolated plugin operation completes");
    };
    auto snapshot = [&](NSString *name) {
        [self.root layoutSubtreeIfNeeded];
        NSView *v = self.root;
        NSBitmapImageRep *rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
        [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                  stringByAppendingPathComponent:name]
                   atomically:YES],
              "three-track native screenshot");
    };
    try {
        check(self.renderPath != nil, "isolated notes and preferences");
        [self stop];
        self.muted = YES;
        editor.load(demo());
        auto original = editor.state.audio;
        Frame n = original.frames();
        Document keyed = original;
        keyed.keys.analysed = true;
        keyed.keys.regions = {{{0, n / 2}, {0, false}, 1, true, 101, KeyTarget{-1, 2}},
                              {{n / 2, n}, {5, false}, 1, true, 102, {}}};
        editor.load(keyed);
        [self refresh];
        [self chooseKeyRegion:101];
        check(self.window.firstResponder == self.root.keyLane, "Key selection owns keyboard focus");
        NSEvent *del = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                        location:NSZeroPoint
                                   modifierFlags:0
                                       timestamp:0
                                    windowNumber:self.window.windowNumber
                                         context:nil
                                      characters:@"\177"
                     charactersIgnoringModifiers:@"\177"
                                       isARepeat:NO
                                         keyCode:51];
        [NSApp postEvent:del atStart:YES];
        for (int i = 0; i < 20; ++i)
            pump();
        check(editor.state.audio.keys.regions.size() == 1 &&
                  editor.state.audio.samples({0, n}) == keyed.samples({0, n}),
              "native Delete removes only Key metadata and preserves audio");
        check(pendingKeyPlan(editor.state.audio).empty() &&
                  !editor.state.audio.keys.excluded.empty(),
              "deleted Key range is excluded from pitch processing");
        [self command:@20];
        check(editor.state.audio.keys.regions.size() == 2, "Key deletion can be undone");
        [self select:{48000, 96000}];
        [self.window makeFirstResponder:self.root.wave];
        auto menu = [self.root.wave selectionMenu];
        check([menu itemWithTag:26] && [menu itemWithTag:23] && [menu itemWithTag:48] &&
                  [menu itemWithTag:30],
              "selection context menu exposes edit and audition actions");
        uint64_t revision = editor.state.audio.revision;
        check(editor.state.selection.size() == 48000 && !self.playing,
              "building menu preserves selection and does not start playback");
        SKSelectionMenuProbe *probe =
            [[SKSelectionMenuProbe alloc] initWithFrame:self.root.wave.frame];
        probe.owner = self;
        [self.root addSubview:probe];
        NSPoint rightLocation = [probe convertPoint:NSMakePoint(200, 80) toView:nil];
        NSEvent *right = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown
                                            location:rightLocation
                                       modifierFlags:0
                                           timestamp:0
                                        windowNumber:self.window.windowNumber
                                             context:nil
                                         eventNumber:1
                                          clickCount:1
                                            pressure:1];
        NSTimer *menuTimer = [NSTimer timerWithTimeInterval:.15
                                                    repeats:NO
                                                      block:^(NSTimer *t) {
                                                          [probe.observedMenu cancelTracking];
                                                      }];
        [NSRunLoop.mainRunLoop addTimer:menuTimer forMode:NSRunLoopCommonModes];
        [probe rightMouseDown:right];
        check(probe.observedMenu && !self.playing && editor.state.selection.size() == 48000,
              "actual selection right-click opens menu without audition");
        [probe removeFromSuperview];
        [self.window makeFirstResponder:self.root.wave];
        [self command:[menu itemWithTag:26]];
        for (int i = 0; i < 1000 && self.busy; ++i)
            pump();
        check(editor.state.audio.frames() < n, "Delete from waveform still removes audio");
        [self command:@20];
        check(editor.state.audio.revision == revision, "waveform delete undo restores original");
        editor.load(original);
        [self select:{0, 0}];
        [self.root.wave rightMouseDown:right];
        check(self.playing && editor.state.selection.empty(),
              "no-selection right-click still auditions");
        [self stop];
        [self select:{48000, 240000}];
        [self showParallel];
        check(self.branchTracks.count == 3 && parallelRange.begin == 48000 &&
                  parallelRange.end == 240000,
              "new workspace opens three tracks for selection");
        check(self.root.saveButtons.count == 3 && branchGraph.tracks[1].mute &&
                  branchGraph.tracks[2].mute,
              "original output default and existing save actions retained");
        SKBranchTrack *a = (SKBranchTrack *)self.branchTracks[0],
                      *b = (SKBranchTrack *)self.branchTracks[1];
        check(a.add.enabled && b.add.enabled, "inserts available on original and effects tracks");
        a.gain.stringValue = @"18";
        [a controlChanged:a.gain];
        check(branchGraph.tracks[0].faderDB == 18, "track gain accepts +18 dB");
        a.gain.stringValue = @"-inf";
        [a controlChanged:a.gain];
        check(branchGain(branchGraph.tracks[0].faderDB) == 0,
              "track gain supports exact negative infinity");
        a.gain.stringValue = @"0";
        [a controlChanged:a.gain];
        [self.window makeFirstResponder:a.gain];
        a.gain.currentEditor.string = @"3";
        [self.window makeFirstResponder:b.canvas];
        check(branchGraph.tracks[0].faderDB == 3,
              "leaving an edited field commits value without Return");
        a.gain.stringValue = @"30";
        [a controlChanged:a.gain];
        [self parallelApplyAction:nil];
        check(self.branchInputInvalid && !self.branchBusy && self.branchWorkspace,
              "invalid field prevents applying stale settings");
        a.gain.stringValue = @"0";
        [a controlChanged:a.gain];
        [self.root layoutSubtreeIfNeeded];
        NSPoint location = [a.canvas convertPoint:NSMakePoint(200, 80) toView:nil];
        NSEvent *click = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                            location:location
                                       modifierFlags:0
                                           timestamp:0
                                        windowNumber:self.window.windowNumber
                                             context:nil
                                         eventNumber:0
                                          clickCount:2
                                            pressure:1];
        [a.canvas mouseDown:click];
        [a.canvas mouseUp:click];
        check(branchGraph.tracks[0].gain.points.size() == 1,
              "double-click creates editable automation point");
        self.branchPointValue.stringValue = @"-6";
        [self branchPointChanged:self.branchPointValue];
        check(branchGraph.tracks[0].gain.points[0].value == -6,
              "numeric automation editing updates selected node");
        [a.canvas removePoint:nil];
        check(branchGraph.tracks[0].gain.points.empty(),
              "automation node deletion leaves audio unchanged");
        HostedEffect effect;
        effect.format = "AU";
        effect.identifier = "aufx/dcmp/appl";
        effect.name = "Apple Dynamics Processor";
        [self probeBranchEffect:effect track:1];
        wait();
        check(branchGraph.tracks[1].effects.size() == 1 &&
                  !branchGraph.tracks[1].effects[0].parameters.empty(),
              "real AU insert loads parameter controls in helper");
        [b.inserts selectItemAtIndex:0];
        [b insertSelected:nil];
        [b.automation selectItemAtIndex:1];
        [b parameterSelected:nil];
        auto *curve = [b.canvas curve];
        curve->put(0, curve->value);
        curve->put(parallelRange.size() - 1, curve->value);
        check(curve == &branchGraph.tracks[1].effects[0].parameters[0].curve,
              "plugin parameters use their own automation lane");
        b.mute.state = NSControlStateValueOff;
        [b controlChanged:b.mute];
        b.solo.state = NSControlStateValueOn;
        [b controlChanged:b.solo];
        check(!branchAudible(branchGraph, 0) && branchAudible(branchGraph, 1),
              "Solo and Mute route actual tracks");
        snapshot(@"branch-standard.png");
        [self.window setContentSize:NSMakeSize(1080, 700)];
        snapshot(@"branch-minimum.png");
        auto before = editor.state.audio;
        branchCursor = 0;
        [self parallelAudition:nil];
        wait();
        check(self.playing && self.previewing && editor.state.audio.revision == before.revision,
              "three-track audition uses player without modifying editor");
        auto preview = parallelSource.samples({0, n});
        auto mixedPreview = [self branchPlaybackSamples:parallelRange];
        std::copy(mixedPreview.begin(), mixedPreview.end(),
                  preview.begin() + parallelRange.begin * parallelSource.channels);
        [self stopParallel:nil];
        [self parallelApplyAction:nil];
        wait();
        check(!self.branchWorkspace && editor.state.audio.frames() == n &&
                  editor.state.audio.samples({0, n}) == preview,
              "apply matches audition and keeps duration");
        check(editor.state.audio.samples({0, 48000}) == before.samples({0, 48000}) &&
                  editor.state.audio.samples({240000, n}) == before.samples({240000, n}) &&
                  editor.state.audio.samples({48000, 48001}) == before.samples({48000, 48001}) &&
                  editor.state.audio.samples({239999, 240000}) == before.samples({239999, 240000}),
              "outside range and internal blend endpoints stay original");
        auto savedPath =
            std::filesystem::path(str(self.renderPath)).parent_path() / "branch-save.wav";
        writeAudio(editor.state.audio, savedPath,
                   Encoding::pcm(editor.state.audio.rate, editor.state.audio.channels, 32, true),
                   nullptr, true);
        auto reread = readAudio(savedPath);
        check(reread.frames() == n && reread.samples({0, n}) == editor.state.audio.samples({0, n}),
              "applied mix saves and reads back as float WAV");
        auto final = editor.state.audio.samples({0, n});
        [self command:@20];
        check(editor.state.audio.samples({0, n}) == before.samples({0, n}),
              "one undo restores all three-track processing");
        [self command:@21];
        check(editor.state.audio.samples({0, n}) == final, "one redo restores mixed result");
        [self showParallel];
        uint64_t prior = editor.state.audio.revision;
        [self parallelApplyAction:nil];
        [self cancelParallel:nil];
        for (int i = 0; i < 30; ++i)
            pump();
        check(editor.state.audio.revision == prior && !self.branchWorkspace,
              "cancelling worker never commits late output");
        [self select:{0, 0}];
        [self showParallel];
        check(parallelRange.size() == n, "no selection targets whole audio");
        [self cancelParallel:nil];
        std::cout << "BRANCH UI CHECKS PASSED: " << checks << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "BRANCH UI FAIL after " << checks << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
