@implementation SKApp (ModeFeedbackChecks)
- (void)runModeFeedbackChecks {
    int checks = 0;
    auto check = [&](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++checks << " " << name << std::endl;
    };
    auto pump = [] {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
        if (event)
            [NSApp sendEvent:event];
    };
    auto wait = [&] {
        for (int i = 0; i < 4000 && self.branchBusy; ++i)
            pump();
        check(!self.branchBusy, "background render finishes");
    };
    auto snapshot = [&](NSView *view, NSString *name) {
        [view layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                  stringByAppendingPathComponent:name]
                   atomically:YES],
              "native screenshot saved");
    };
    auto rightKey = [&](Frame frame, bool control = false) {
        [self.root layoutSubtreeIfNeeded];
        NSPoint p =
            [self.root.keyLane convertPoint:NSMakePoint([self.root.wave xAt:frame], 16) toView:nil];
        NSEvent *event = [NSEvent
            mouseEventWithType:control ? NSEventTypeLeftMouseDown : NSEventTypeRightMouseDown
                      location:p
                 modifierFlags:control ? NSEventModifierFlagControl : 0
                     timestamp:0
                  windowNumber:self.window.windowNumber
                       context:nil
                   eventNumber:1
                    clickCount:1
                      pressure:1];
        if (control)
            [self.root.keyLane mouseDown:event];
        else
            [self.root.keyLane rightMouseDown:event];
        for (int i = 0; i < 4000 && self.keyCreationBusy; ++i)
            pump();
        check(!self.keyCreationBusy, "blank definition prefill finishes");
    };
    auto space = [&] {
        NSEvent *event = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                          location:NSZeroPoint
                                     modifierFlags:0
                                         timestamp:0
                                      windowNumber:self.window.windowNumber
                                           context:nil
                                        characters:@" "
                       charactersIgnoringModifiers:@" "
                                         isARepeat:NO
                                           keyCode:49];
        [NSApp postEvent:event atStart:YES];
        for (int i = 0; i < 5; ++i)
            pump();
    };
    try {
        check(self.renderPath != nil, "isolated notes and settings");
        [self stop];
        self.muted = YES;
        Document original = demo();
        Frame n = original.frames();
        Document keyed = original;
        keyed.keys.analysed = true;
        keyed.keys.regions = {{{0, n / 3}, {7, false}, 1, true, 101, KeyTarget{2, 0}}};
        keyed.keys.excluded = {{n / 3, n}};
        editor.load(keyed);
        [self refresh];
        uint64_t revision = editor.state.audio.revision;
        rightKey(n / 2);
        check(self.keyCreatePopover.shown && keyCreationGap.begin == n / 3 &&
                  keyCreationGap.end == n,
              "blank Key lane right-click offers entire available gap");
        check(!self.playing && !self.analysingKeys && editor.state.audio.revision == revision,
              "opening definition does not play, analyse, or edit");
        snapshot(self.keyCreatePopover.contentViewController.view, @"key-create.png");
        [self.keyCreatePopover close];
        check(editor.state.audio.revision == revision && !editor.canUndo(),
              "dismissed definition leaves no history");
        rightKey(n / 2, true);
        check(self.keyCreatePopover.shown, "Control-click also creates in blank lane");
        self.keyCreateValue.stringValue = @"bad";
        [self createSelectedKeyRegion:nil];
        check(editor.state.audio.revision == revision && self.keyCreatePopover.shown,
              "invalid Key does not create block");
        self.keyCreateValue.stringValue = @"1=F";
        self.keyCreateStart.stringValue = @"0";
        [self createSelectedKeyRegion:nil];
        check(editor.state.audio.revision == revision, "creation cannot overwrite adjacent block");
        self.keyCreateStart.stringValue = ns(std::to_string((n / 2) / original.rate));
        self.keyCreateEnd.stringValue = ns(std::to_string((n * 3 / 4) / original.rate));
        [self createSelectedKeyRegion:nil];
        check(!self.keyCreatePopover.shown && editor.state.audio.keys.regions.size() == 2,
              "explicit creation commits one new block");
        auto created = editor.state.audio.keys.regions[1];
        check(created.confirmed && numberedKey(created.key) == "1=F" && !created.target &&
                  created.id != 101,
              "new block is confirmed current Key with no automatic target");
        check(editor.state.audio.samples({0, n}) == original.samples({0, n}) &&
                  editor.state.audio.keys.regions[0].target->numberedTonic == 2,
              "creation preserves audio and neighbour target");
        auto gaps = editor.state.audio.keys.excluded;
        check(gaps.size() == 2 && gaps[0].begin == n / 3 && gaps[0].end == n / 2 &&
                  gaps[1].begin == n * 3 / 4 && gaps[1].end == n,
              "only explicitly recreated range is removed from exclusions");
        KeyMap automatic;
        automatic.analysed = true;
        automatic.regions = {{{0, n}, {0, false}, .5, false, 202, {}}};
        auto preserved = preserveConfirmed(automatic, editor.state.audio.keys, n);
        check(std::any_of(preserved.regions.begin(), preserved.regions.end(),
                          [&](auto &r) { return r.id == created.id && r.confirmed; }),
              "reanalysis merge preserves manual definition");
        [self command:@20];
        check(editor.state.audio.keys.regions.size() == 1 &&
                  editor.state.audio.keys.excluded.size() == 1,
              "one undo restores blank and exclusions");
        [self command:@21];
        check(editor.state.audio.keys.regions.size() == 2, "one redo restores definition");
        rightKey(n * 5 / 8);
        check(self.keyTargetPopover.shown && targetKeyID == created.id,
              "right-click created block opens usual target editor");
        [self.keyTargetPopover close];
        Document empty = original;
        empty.keys.analysed = true;
        editor.load(empty);
        [self refresh];
        rightKey(n / 2);
        check(self.keyCreatePopover.shown && keyCreationGap.size() == n,
              "fully empty Key lane supports creation");
        [self.keyCreatePopover close];
        editor.load(original);
        [self select:{48000, 240000}];
        [self refresh];
        auto window = self.window;
        auto selection = editor.state.selection;
        [self command:@48];
        [self.root layoutSubtreeIfNeeded];
        check(self.window == window && self.window.contentView == self.root &&
                  !self.window.attachedSheet && self.branchWorkspace.superview == self.root &&
                  self.branchTracks.count == 3,
              "branch action switches the existing main window without sheet");
        check(self.root.wave.hidden && self.root.inspectorScroll.hidden &&
                  !self.root.fileLabel.hidden && !self.root.transportButtons[1].hidden &&
                  self.root.transportButtons[1].enabled,
              "branch mode replaces editor body and retains active main transport");
        check(parallelRange.begin == selection.begin && parallelRange.end == selection.end,
              "mode uses entry selection");
        auto workspace = self.branchWorkspace;
        [self showParallel];
        check(self.branchWorkspace == workspace, "reentering mode does not reset draft");
        SKBranchWorkspace *initialView = (SKBranchWorkspace *)self.branchWorkspace;
        check(NSIntersectsRect(self.branchTracks[0].frame,
                               initialView.trackScroll.contentView.bounds),
              "first track is visible immediately without resize");
        snapshot(self.root, @"mode-standard.png");
        [self.window setContentSize:NSMakeSize(1080, 700)];
        [self.root layoutSubtreeIfNeeded];
        SKBranchWorkspace *view = (SKBranchWorkspace *)self.branchWorkspace;
        check(view.trackScroll.contentSize.height < view.trackContent.bounds.size.height &&
                  NSMaxY(view.frame) <= self.root.transportButtons[1].frame.origin.y &&
                  view.apply.frame.origin.y >= 0,
              "minimum window scrolls tracks while keeping apply and main transport visible");
        snapshot(self.root, @"mode-minimum.png");
        [view.trackScroll.contentView scrollToPoint:NSZeroPoint];
        [view.trackScroll reflectScrolledClipView:view.trackScroll.contentView];
        check(NSIntersectsRect(self.branchTracks[2].frame, view.trackScroll.contentView.bounds),
              "minimum window can scroll to third track controls");
        [self.window setContentSize:NSMakeSize(1440, 1000)];
        [self.root layoutSubtreeIfNeeded];
        snapshot(self.root, @"mode-large.png");
        [self.window setContentSize:NSMakeSize(1280, 820)];
        [self.root layoutSubtreeIfNeeded];
        SKBranchTrack *a = (SKBranchTrack *)self.branchTracks[0];
        [self.window makeFirstResponder:a.gain];
        a.gain.currentEditor.string = @"-6";
        [self.root.transportButtons[1] performClick:nil];
        wait();
        check(branchGraph.tracks[0].faderDB == -6 && self.playing && self.previewing &&
                  editor.state.audio.revision == original.revision,
              "main play commits pending field and auditions draft without editing");
        auto preview = parallelSource.samples({0, n});
        auto mixedPreview = [self branchPlaybackSamples:parallelRange];
        std::copy(mixedPreview.begin(), mixedPreview.end(),
                  preview.begin() + parallelRange.begin * parallelSource.channels);
        [self.root.transportButtons[2] performClick:nil];
        check(self.paused && !self.playing, "main pause controls branch preview");
        [self.root.transportButtons[2] performClick:nil];
        check(self.playing && !self.paused, "main pause resumes branch preview");
        [self.window makeFirstResponder:a.canvas];
        space();
        check(!self.playing && !self.branchBusy, "space stops branch preview in main window");
        [self command:@37];
        space();
        wait();
        check(self.playing && self.previewing, "space starts branch preview from mode cursor");
        space();
        [self parallelApplyAction:nil];
        wait();
        [self.root layoutSubtreeIfNeeded];
        check(!self.branchWorkspace && !self.panelOpen && !self.root.wave.hidden &&
                  !self.root.inspectorScroll.hidden,
              "apply returns to normal editor in same window");
        check(editor.state.audio.samples({0, n}) == preview && editor.state.audio.frames() == n,
              "mode application equals preview with unchanged duration");
        check(editor.state.audio.samples({0, 48000}) == original.samples({0, 48000}) &&
                  editor.state.audio.samples({240000, n}) == original.samples({240000, n}),
              "audio outside mode selection stays unchanged");
        [self command:@20];
        check(editor.state.audio.samples({0, n}) == original.samples({0, n}),
              "mode apply is one undo");
        [self command:@21];
        check(editor.state.audio.samples({0, n}) == preview, "mode apply is one redo");
        [self showParallel];
        [self parallelAudition:nil];
        [self cancelParallel:nil];
        for (int i = 0; i < 40; ++i)
            pump();
        check(!self.branchWorkspace && !self.panelOpen &&
                  editor.state.audio.samples({0, n}) == preview,
              "cancel mode invalidates worker and preserves audio");
        [self select:{0, 0}];
        [self showParallel];
        check(parallelRange.size() == n, "no selection enters whole-file mode");
        a = (SKBranchTrack *)self.branchTracks[0];
        a.gain.stringValue = @"-3";
        [a controlChanged:a.gain];
        auto prior = editor.state.audio.revision;
        NSMenuItem *copy = [self item:@"保存为副本" key:@"" tag:16];
        check([self validateMenuItem:copy] && self.root.saveButtons[1].enabled,
              "existing save actions are available in mode");
        [self.root.saveButtons[1] performClick:nil];
        wait();
        check(!self.branchWorkspace && self.savePanel &&
                  self.window.attachedSheet == self.savePanel &&
                  editor.state.audio.revision != prior,
              "save-copy applies draft before opening existing format chooser");
        [self.savePanel cancel:nil];
        for (int i = 0; i < 100 && self.savePanel; ++i)
            pump();
        check(!self.savePanel && !self.panelOpen && editor.state.audio.revision != prior,
              "cancel saving retains the applied edit");
        [self command:@20];
        check(editor.state.audio.revision == prior, "save-triggered apply is one undo");
        std::cout << "MODE FEEDBACK CHECKS PASSED: " << checks << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "MODE FEEDBACK FAIL after " << checks << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
