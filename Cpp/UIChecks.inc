// Compiled only by check-cpp-ui.sh. Exercises this application's own AppKit objects.
#include <fstream>
#include <iostream>

@implementation SKApp (UIChecks)
- (void)runUIChecks {
    int checks = 0;
    auto check = [&](bool condition, const char *name) {
        ++checks;
        if (!condition)
            throw std::runtime_error(name);
        std::cout << "PASS " << name << std::endl;
    };
    auto spin = [](double seconds) {
        NSDate *until = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (until.timeIntervalSinceNow > 0) {
            NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                                   inMode:NSDefaultRunLoopMode
                                                  dequeue:YES];
            if (event)
                [NSApp sendEvent:event];
        }
    };
    auto key = [&](unsigned short code, bool repeat = false) {
        NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                      location:NSZeroPoint
                                 modifierFlags:0
                                     timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:self.window.windowNumber
                                       context:nil
                                    characters:code == 14 ? @"e" : @" "
                   charactersIgnoringModifiers:code == 14 ? @"e" : @" "
                                     isARepeat:repeat
                                       keyCode:code];
        [NSApp postEvent:e atStart:NO];
        spin(.06);
    };
    try {
        check(self.renderPath != nil, "isolated notes path required");
        editor.load(demo());
        self.fileName = @"C++ UI check";
        self.muted = YES;
        [self select:{48000, 480000}];
        [self.window makeKeyAndOrderFront:nil];
        [self.window makeFirstResponder:self.root.wave];
        check([NSApp.mainMenu itemWithTitle:@"工作流"].submenu.numberOfItems == 3, "workflow menu");
        [self command:@61];
        check(self.workflow.visible, "workflow window opens");
        [self.workflow close];
        [self.window makeKeyAndOrderFront:nil];
        [self.window makeFirstResponder:self.root.wave];
        key(49);
        spin(.4);
        check(self.playing && self.playhead > 56000 && scheduled > 48000 + 6144,
              "space starts and advances real player");
        for (int i = 0; i < 8; ++i)
            key(49, true);
        check(self.playing, "space autorepeat stays playing");
        key(49);
        check(!self.playing && !self.paused, "space stops once");
        [self command:@30];
        spin(.15);
        [self command:@35];
        Frame pausedAt = self.playhead;
        spin(.2);
        check(self.paused && !self.playing && self.playhead == pausedAt, "pause holds position");
        [self command:@35];
        spin(.2);
        check(self.playing && self.playhead > pausedAt, "pause resumes");
        [self stop];
        [self select:{1000, 1216}];
        self.loop = YES;
        [self command:@30];
        spin(.25);
        check(self.playing && self.playhead >= 1000 && self.playhead < 1216,
              "short selection loops");
        [self stop];
        self.loop = NO;
        [self select:{1000, 1001}];
        [self command:@30];
        spin(.25);
        check(!self.playing, "single-frame playback finishes");
        [self select:{96000, 144000}];
        Frame before = editor.state.audio.frames();
        [self command:@26];
        for (int i = 0; self.busy && i < 200; ++i)
            spin(.02);
        check(!self.busy && editor.state.audio.frames() == before - 48000 - 720,
              "UI delete applies overlap");
        [self command:@20];
        check(editor.state.audio.frames() == before, "UI undo restores frames");
        editor.adjustGain(4);
        [self flushGain];
        check(editor.pendingDB == 0 && editor.canUndo(), "gain commits from UI");
        [self command:@20];
        double beforeZoom = editor.viewLength;
        [self.root.editButtons[1] performClick:nil];
        check(editor.viewLength < beforeZoom, "zoom toolbar operates");
        key(14);
        check(editor.viewLength == beforeZoom, "E restores previous viewport");
        [self select:{1, 1001}];
        self.root.units.selectedSegment = 0;
        [self unitsChanged:self.root.units];
        check([self.root.timeFields[0].stringValue hasSuffix:@"000021"],
              "time field retains sub-millisecond selection");
        self.root.units.selectedSegment = 1;
        [self unitsChanged:self.root.units];
        check([self.root.timeFields[0].stringValue isEqualToString:@"1"],
              "sample segment shows exact frame");
        self.root.timeFields[0].stringValue = @"100";
        self.root.timeFields[1].stringValue = @"300";
        [self.root.editButtons[10] performClick:nil];
        check(editor.state.selection.begin == 100 && editor.state.selection.end == 300,
              "set endpoints applies both fields");
        [self.root.timeFields[0] selectText:nil];
        self.root.timeFields[0].currentEditor.string = @"150";
        [self.root.editButtons[10] performClick:nil];
        check(editor.state.selection.begin == 150 && editor.state.selection.end == 300,
              "set endpoints commits active field editor text");
        self.root.units.selectedSegment = 0;
        [self unitsChanged:self.root.units];
        bool mutedBefore = self.muted;
        auto audioRevision = editor.state.audio.revision;
        [self.root.mute performClick:nil];
        check(self.muted != mutedBefore && editor.state.audio.revision == audioRevision,
              "monitor mute leaves document unchanged");
        [self.root.mute performClick:nil];
        self.root.tabs.selectedSegment = 1;
        [self tabChanged:self.root.tabs];
        check(!self.root.markerControls[0].hidden && self.root.units.hidden,
              "marker tab switches content");
        size_t count = editor.state.audio.markers.size();
        [self.root.editButtons[9] performClick:nil];
        check(editor.state.audio.markers.size() == count + 1, "marker tab adds marker");
        NSButton *marker = (NSButton *)self.root.markerControls[1];
        [marker performClick:nil];
        check(self.playhead == editor.state.audio.markers[0].frame,
              "marker row navigates to frame");
        self.root.selectedMarkerIndex = 0;
        [self command:@77];
        check(editor.state.audio.markers.size() == count, "marker delete action");
        [self command:@20];
        [self command:@20];
        self.root.tabs.selectedSegment = 0;
        [self tabChanged:self.root.tabs];
        // A transient at one sample must still be captured between UI timer ticks.
        std::vector<float> transient(48000 * 2, 0);
        transient[2000 * 2] = .99;
        transient[2000 * 2 + 1] = .5;
        auto originalAudio = editor.state.audio;
        editor.load(Document::from(48000, 2, std::move(transient)));
        [self select:{0, 0}];
        [self command:@81];
        [self command:@30];
        spin(.3);
        check(holds[0] > .98 && holds[1] > .49,
              "source meter catches transient between ticks while muted");
        [self stop];
        [self.root.meters.peakButtons[0] performClick:nil];
        check(holds[0] == 0 && holds[1] == 0 && !clipped[0],
              "peak reset button clears hold and clip");
        editor.load(originalAudio);
        [self select:{96000, 264000}];
        bool icons = true;
        for (SKActionButton *b in self.root.toolButtons)
            icons &= symbolImage(b.symbol, 15, NSColor.whiteColor) != nil;
        check(icons, "all toolbar symbols resolve");
        [self saveCopy];
        spin(.3);
        check(self.savePanel != nil && self.window.attachedSheet != nil,
              "native copy format sheet opens");
        [self.savePanel cancel:nil];
        spin(.3);
        check(!self.panelOpen && self.savePanel == nil, "copy cancel releases editor");
        [self showNotes];
        check(!self.notesOverlay.hidden && self.notesOverlay.superview == self.root,
              "notes open inside main window");
        self.notesText.string = @"中文使用建议\n保留内容";
        check([self saveNotes], "notes save");
        [self command:@71];
        [self showNotes];
        check([self.notesText.string containsString:@"保留内容"], "notes reopen preserves body");
        [self command:@71];
        NSRect original = self.window.frame;
        [self.window maximize:nil];
        spin(.35);
        check(NSEqualRects(self.window.frame, self.window.screen.visibleFrame), "window maximizes");
        [self.window maximize:nil];
        spin(.35);
        check(NSEqualRects(self.window.frame, original), "window restores");
        auto snapshot = [&](NSString *name) {
            [self.root layoutSubtreeIfNeeded];
            spin(.08);
            self.root.needsDisplay = YES;
            [self.root displayIfNeeded];
            NSBitmapImageRep *image =
                [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
            [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:image];
            NSString *path = [[self.renderPath stringByDeletingLastPathComponent]
                stringByAppendingPathComponent:name];
            check([[image representationUsingType:NSBitmapImageFileTypePNG
                                       properties:@{}] writeToFile:path atomically:YES],
                  str(name).c_str());
        };
        [self.window setContentSize:NSMakeSize(1080, 700)];
        [self.root layoutSubtreeIfNeeded];
        check(NSMaxX(self.root.saveButtons.lastObject.frame) < NSMinX(self.root.notes.frame),
              "minimum width buttons do not overlap");
        check(NSMaxY(self.root.inspectorScroll.frame) <= NSMinY(self.root.meters.frame),
              "inspector scroll stays above transport");
        snapshot(@"restored-small.png");
        self.root.tabs.selectedSegment = 1;
        [self tabChanged:self.root.tabs];
        snapshot(@"restored-markers.png");
        self.root.tabs.selectedSegment = 0;
        [self tabChanged:self.root.tabs];
        self.root.units.selectedSegment = 1;
        [self unitsChanged:self.root.units];
        editor.viewStart = 95980;
        editor.viewLength = 80;
        [self refresh];
        snapshot(@"restored-samples.png");
        [self.window setContentSize:NSMakeSize(1280, 820)];
        self.root.units.selectedSegment = 0;
        editor.fit();
        [self select:{96000, 264000}];
        [self command:@30];
        spin(.25);
        snapshot(@"restored-playing.png");
        [self stop];
        [self showNotes];
        snapshot(@"restored-notes.png");
        [self command:@71];
        [self select:{0, 0}];
        check(!self.root.overview.hidden, "overview remains visible after notes close");
        snapshot(@"restored-full.png");
        [self select:{96000, 264000}];
        snapshot(self.renderPath.lastPathComponent);
        self.busy = YES;
        self.status = @"正在处理音频…";
        [self refresh];
        check(!self.root.busyOverlay.hidden, "busy operation shows blocking progress overlay");
        snapshot(@"restored-busy.png");
        self.busy = NO;
        [self refresh];
        auto document = editor.state.audio;
        auto waitPitch = [&] {
            for (int i = 0; self.busy && i < 600; ++i)
                spin(.02);
            check(!self.busy, "pitch worker finishes");
        };
        NSMenuItem *pitchItem = [[NSApp.mainMenu itemWithTitle:@"工具"].submenu itemWithTag:46];
        check(pitchItem && [self validateMenuItem:pitchItem],
              "Tools menu enables transpose for audio");
        [self select:{48000, 432000}];
        uint64_t originalRevision = editor.state.audio.revision;
        [self command:@46];
        spin(.15);
        check(self.pitchPanel && self.panelOpen && ![self canEdit],
              "pitch sheet locks document edits");
        [self.pitchPanel makeFirstResponder:nil];
        self.pitchField.stringValue = @"abc";
        [self.pitchApply performClick:nil];
        check(!self.busy && editor.state.audio.revision == originalRevision && self.pitchPanel,
              "invalid pitch keeps sheet open and document unchanged");
        self.pitchField.stringValue = @"25";
        [self.pitchApply performClick:nil];
        check(!self.busy && self.pitchPanel, "out of range pitch rejected in UI");
        self.pitchField.stringValue = @"1";
        [self.pitchUp performClick:nil];
        check(self.pitchField.doubleValue == 2, "pitch stepper updates semitone field");
        [self.pitchPanel makeFirstResponder:nil];
        self.pitchField.stringValue = @"0.5";
        self.loop = YES;
        [self.pitchPreview performClick:nil];
        waitPitch();
        spin(.2);
        check(self.previewing && self.playing && editor.state.audio.revision == originalRevision,
              "pitch preview plays without committing");
        spin(5.3);
        check(!self.playing && self.pitchPanel && self.loop,
              "pitch preview ends after five seconds even with loop enabled");
        self.loop = NO;
        [self cancelTranspose:nil];
        check(!self.pitchPanel && !self.panelOpen &&
                  editor.state.audio.revision == originalRevision,
              "pitch cancel preserves document and closes sheet");
        [self command:@46];
        [self.pitchPanel makeFirstResponder:nil];
        self.pitchField.stringValue = @"0";
        [self.pitchApply performClick:nil];
        check(!self.pitchPanel && editor.state.audio.revision == originalRevision,
              "zero semitone application does not create edit");
        [self command:@46];
        [self.pitchPanel makeFirstResponder:nil];
        self.pitchField.stringValue = @"2";
        spin(.1);
        NSView *pitchView = self.pitchPanel.contentView;
        [pitchView displayIfNeeded];
        NSBitmapImageRep *pitchImage =
            [pitchView bitmapImageRepForCachingDisplayInRect:pitchView.bounds];
        [pitchView cacheDisplayInRect:pitchView.bounds toBitmapImageRep:pitchImage];
        [[pitchImage representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
            writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                            stringByAppendingPathComponent:@"transpose-panel.png"]
             atomically:YES];
        [self.pitchApply performClick:nil];
        waitPitch();
        check(!self.pitchPanel && !self.panelOpen &&
                  editor.state.audio.revision != originalRevision &&
                  editor.state.audio.frames() == document.frames(),
              "apply pitch commits without changing duration");
        [self command:@20];
        check(editor.state.audio.revision == originalRevision &&
                  editor.state.selection.begin == 48000 && editor.state.selection.end == 432000,
              "one UI undo restores pitch and selection");
        [self command:@46];
        [self.pitchPanel makeFirstResponder:nil];
        self.pitchField.stringValue = @"12";
        [self.pitchApply performClick:nil];
        [self cancelTranspose:nil];
        waitPitch();
        check(editor.state.audio.revision == originalRevision && !self.panelOpen,
              "cancel in-flight pitch never commits later");
        editor.load(Document());
        check(![self validateMenuItem:pitchItem], "empty document disables transpose");
        self.fileName = @"未打开音频";
        self.playhead = 0;
        self.status = @"打开一段音频，开始剪辑";
        [self refresh];
        snapshot(@"restored-empty.png");
        editor.load(document);
        std::cout << "UI checks: " << checks << ", failures: 0" << std::endl;
        [self stop];
        std::exit(0);
    } catch (const std::exception &e) {
        std::cerr << "UI check failed after " << checks << ": " << e.what() << std::endl;
        [self stop];
        std::exit(1);
    }
}
@end
