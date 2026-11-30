// Compiled only by check-cpp-ui.sh. Exercises this application's own AppKit objects.
#include "KeyFixtures.hpp"
#include <fstream>
#include <iostream>

@interface SKTooltipProbe : SKKeyLane
@property BOOL invalidOwner;
@property NSUInteger registeredTips;
@property(weak) id observedOwner;
@end
@implementation SKTooltipProbe
- (NSToolTipTag)addToolTipRect:(NSRect)rect owner:(id)owner userData:(void *)data {
    self.invalidOwner |= owner != self;
    self.observedOwner = owner;
    self.registeredTips++;
    return [super addToolTipRect:rect owner:owner userData:data];
}
@end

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
        // Wait for the first HAL render on a cold device without weakening the progress check.
        for (int i = 0; self.playing && self.playhead <= 56000 && i < 100; ++i)
            spin(.01);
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
        auto snapshotPanel = [&](NSPanel *panel, NSString *name) {
            [panel.contentView layoutSubtreeIfNeeded];
            spin(.1);
            [panel.contentView displayIfNeeded];
            NSBitmapImageRep *image =
                [panel.contentView bitmapImageRepForCachingDisplayInRect:panel.contentView.bounds];
            [panel.contentView cacheDisplayInRect:panel.contentView.bounds toBitmapImageRep:image];
            check([[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                      writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                      stringByAppendingPathComponent:name]
                       atomically:YES],
                  str(name).c_str());
        };
        // Exercise the actual drawing helpers with missing font and tint values, the failure
        // class in the reported NSDictionary exception. Do not mask production exceptions.
        @try {
            NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(360, 100)];
            [image lockFocus];
            for (int missing = 1; missing <= 3; ++missing) {
                auto attributes =
                    drawingAttributes(missing & 1 ? nil : [NSFont systemFontOfSize:10],
                                      missing & 2 ? nil : NSColor.labelColor);
                NSFont *font = attributes[NSFontAttributeName];
                check(font.pointSize > 0 && attributes[NSForegroundColorAttributeName] != nil &&
                          [@"00:01:00.000" sizeWithAttributes:attributes].width > 0,
                      "missing font/color falls back to drawable, measurable attributes");
                [@"00:01:00.000" drawAtPoint:NSMakePoint(0, missing * 20)
                              withAttributes:attributes];
            }
            label(@"00:01:00.000", NSMakePoint(140, 0), 10, nil, YES);
            textIn(@"1=A", NSMakeRect(140, 30, 100, 20), 12, nil);
            [image unlockFocus];
            check(true, "timeline and region text draw safely with a missing tint");
        } @catch (NSException *exception) {
            throw std::runtime_error("drawing fallback raised " + str(exception.name));
        }
        // A six-minute document uses shared sample storage. Repeated AppKit display passes cross
        // time/sample scales, viewport offsets and autorelease pools without touching audio.
        Document longAudio;
        auto second = keyFixture({6, true}, 48000, 2, 1);
        for (int i = 0; i < 360; ++i)
            longAudio.pieces.insert(longAudio.pieces.end(), second.pieces.begin(),
                                    second.pieces.end());
        longAudio.keys.analysed = true;
        longAudio.keys.regions = {{{0, 45 * 48000}, {6, true}, .8, true, 9001},
                                  {{45 * 48000, 50 * 48000}, {9, false}, .2, false, 9002},
                                  {{50 * 48000, 65 * 48000}, {6, true}, .2, false, 9003},
                                  {{65 * 48000, 360 * 48000}, {9, false}, .2, false, 9004}};
        editor.load(longAudio);
        [self select:{0, 0}];
        uint64_t redrawRevision = editor.state.audio.revision;
        [self.root layoutSubtreeIfNeeded];
        for (int i = 0; i < 96; ++i) {
            @autoreleasepool {
                editor.fit();
                double lengths[] = {360., 60., 15., .001};
                editor.zoom(360. / lengths[i % 4], (40 + i) * 48000.);
                editor.scale = 1 + i % 4;
                [self refresh];
                [self.root displayIfNeeded];
                NSBitmapImageRep *rep =
                    [self.root.wave bitmapImageRepForCachingDisplayInRect:self.root.wave.bounds];
                [self.root.wave cacheDisplayInRect:self.root.wave.bounds toBitmapImageRep:rep];
            }
        }
        check(editor.state.audio.revision == redrawRevision && !editor.dirty() &&
                  editor.state.audio.frames() == 360 * 48000 && editor.state.selection.empty(),
              "96 long-document time/sample zoom and redraw passes preserve audio and selection");
        editor.viewStart = 40 * 48000;
        editor.viewLength = 40 * 48000;
        editor.scale = 1;
        [self refresh];
        check(self.root.keyLane.bounds.size.height == 34 &&
                  NSMinY(self.root.wave.frame) == NSMaxY(self.root.keyLane.frame),
              "single-line Key lane leaves the reclaimed height to the waveform");
        snapshot(@"key-lane-single-line.png");
        // Key analysis stays modeless, keeps applied settings, and rejects stale worker results.
        editor.load(keyFixture({0, false}, 48000, 2, 18));
        selectedKeyID = 0;
        [self select:{0, 0}];
        uint64_t keyAudioRevision = editor.state.audio.revision;
        [self command:@47];
        check(self.keyPanel.visible && !self.panelOpen && !self.busy && [self canEdit],
              "Key parameter window is modeless while analysing");
        check(self.keyWindowField.doubleValue == 15 && self.keyMinimumField.doubleValue == 15,
              "first Key analysis uses 15 second window and 15 second minimum");
        uint64_t submitted = keyGeneration;
        [self applyKeyAnalysis:nil];
        check(keyGeneration == submitted, "analysis rejects duplicate submissions");
        [self select:{24000, 72000}];
        [self command:@30];
        check(self.playing, "wave selection and playback remain usable during Key analysis");
        auto waitKey = [&] {
            for (int i = 0; self.analysingKeys && i < 1000; ++i)
                spin(.02);
            check(!self.analysingKeys, "QM worker finishes");
        };
        waitKey();
        [self stop];
        snapshotPanel(self.keyPanel, @"key-default-15s-piano.png");
        check(editor.state.audio.keys.analysed && editor.state.audio.revision == keyAudioRevision &&
                  self.keyPanel.visible,
              "analysis creates regions without modifying audio or closing window");
        auto applied = editor.state.audio.keys.parameters;
        [self.keyPanel makeFirstResponder:nil];
        self.keyWindowField.stringValue = @"5";
        spin(.05);
        check(editor.state.audio.keys.parameters.windowSeconds == applied.windowSeconds &&
                  !self.analysingKeys,
              "editing analysis seconds does not auto-submit");
        [self.keyApply performClick:nil];
        waitKey();
        check(editor.state.audio.keys.parameters.windowSeconds == 5 && self.keyPanel.visible,
              "Apply commits analysis seconds and keeps floating window open");
        check(self.keyIndicator.doubleValue == 100,
              "completed analysis progress reaches 100 percent");
        auto region = editor.state.audio.keys.regions.front();
        [self.root layoutSubtreeIfNeeded];
        auto laneEvent = [&](NSEventType type, Frame frame) {
            NSPoint point =
                [self.root.keyLane convertPoint:NSMakePoint([self.root.wave xAt:frame], 25)
                                         toView:nil];
            return [NSEvent mouseEventWithType:type
                                      location:point
                                 modifierFlags:0
                                     timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:self.window.windowNumber
                                       context:nil
                                   eventNumber:0
                                    clickCount:1
                                      pressure:1];
        };
        [self.root.keyLane mouseDown:laneEvent(NSEventTypeLeftMouseDown,
                                               (region.range.begin + region.range.end) / 2)];
        [self.root.keyLane
            mouseUp:laneEvent(NSEventTypeLeftMouseUp, (region.range.begin + region.range.end) / 2)];
        check(editor.state.selection.begin == region.range.begin &&
                  editor.state.selection.end == region.range.end,
              "clicking Key region selects its audio");
        [self.keyPanel makeFirstResponder:nil];
        self.keyCorrection.stringValue = @"A minor";
        self.keyStart.stringValue = @"1";
        self.keyEnd.stringValue = @"3";
        [self.keyConfirm performClick:nil];
        auto findConfirmed = [&] {
            for (auto &r : editor.state.audio.keys.regions)
                if (r.id == region.id && r.confirmed && r.key == MusicalKey{9, true} &&
                    r.range.begin == 48000 && r.range.end == 144000)
                    return true;
            return false;
        };
        check(findConfirmed() && [self.keyRegionInfo.stringValue isEqualToString:@"1=C · 已确认"],
              "manual Key and boundaries show correct minor numbered notation");
        [self.keyPanel makeFirstResponder:nil];
        self.keyMinimumField.stringValue = @"2";
        [self.keyApply performClick:nil];
        waitKey();
        check(findConfirmed(), "new analysis preserves manually confirmed region");
        [self.root.keyLane mouseDown:laneEvent(NSEventTypeLeftMouseDown, 144000)];
        [self.root.keyLane mouseDragged:laneEvent(NSEventTypeLeftMouseDragged, 168000)];
        [self.root.keyLane mouseUp:laneEvent(NSEventTypeLeftMouseUp, 168000)];
        check(editor.state.selection.begin == 48000 &&
                  std::abs(editor.state.selection.end - 168000) <= 1,
              "dragging Key boundary changes selected range through mouse events");
        [self command:@20];
        check(findConfirmed(), "Key boundary drag can be undone");
        [self.keyPanel close];
        auto savedRegions = editor.state.audio.keys.regions.size();
        [self showKeyAnalysis];
        check(!self.analysingKeys && self.keyWindowField.doubleValue == 5 &&
                  self.keyMinimumField.doubleValue == 2 &&
                  editor.state.audio.keys.regions.size() == savedRegions,
              "reopening Key window restores applied settings and results");
        [self.root layoutSubtreeIfNeeded];
        snapshot(@"key-regions.png");

        snapshotPanel(self.keyPanel, @"key-parameters.png");
        // Regression for the reported NSToolTipManager use-after-free, across autorelease pools.
        SKTooltipProbe *probe = [[SKTooltipProbe alloc] initWithFrame:self.root.keyLane.frame];
        probe.owner = self;
        [self.root addSubview:probe];
        editor.fit();
        [self refresh];
        for (int i = 0; i < 30; ++i) {
            @autoreleasepool {
                NSBitmapImageRep *rep = [probe bitmapImageRepForCachingDisplayInRect:probe.bounds];
                [probe cacheDisplayInRect:probe.bounds toBitmapImageRep:rep];
            }
        }
        check(probe.registeredTips > 0 && !probe.invalidOwner && probe.observedOwner == probe,
              "tooltip rectangles keep a live view owner after redraw autorelease pools drain");
        auto firstKey = editor.state.audio.keys.regions.front();
        NSPoint tipPoint =
            NSMakePoint([self.root.wave xAt:(firstKey.range.begin + firstKey.range.end) / 2.], 20);
        NSString *tip = [probe view:probe stringForToolTip:0 point:tipPoint userData:nullptr];
        check([tip hasPrefix:[ns(numberedKey(firstKey.key)) stringByAppendingString:@"\n"]] &&
                  ![tip containsString:@"6="] && ![tip containsString:@"major"] &&
                  ![tip containsString:@"minor"],
              "tooltip keeps the simplified signature and current region status");
        auto savedKeys = editor.state.audio.keys;
        editor.state.audio.keys.regions.clear();
        check([[probe view:probe stringForToolTip:0 point:tipPoint userData:nullptr]
                  isEqualToString:@""],
              "late tooltip callback safely handles replaced analysis results");
        editor.state.audio.keys = savedKeys;
        [probe removeFromSuperview];
        probe = nil;
        // The keyboard deliberately silences itself while this app is inactive. Restore focus
        // after the long rendering/analysis checks before posting its native mouse events.
        [NSApp activateIgnoringOtherApps:YES];
        [self.keyPanel makeKeyAndOrderFront:nil];
        spin(.1);
        auto *piano = self.keyPiano;
        bool allKeys = true;
        const int whiteNotes[] = {0, 2, 4, 5, 7, 9, 11}, blackNotes[] = {1, 3, 6, 8, 10};
        for (int i = 0; i < 7; ++i)
            allKeys &= [piano noteAt:NSMakePoint((i + .5) * piano.bounds.size.width / 7, 68)] ==
                       whiteNotes[i];
        for (int i = 0; i < 5; ++i) {
            NSRect r = [piano blackRect:i];
            allKeys &= [piano noteAt:NSMakePoint(NSMidX(r), NSMidY(r))] == blackNotes[i];
        }
        check(allKeys && [piano noteAt:NSMakePoint(-1, 40)] == -1,
              "one octave maps seven white and five black keys with black-key priority");
        auto pianoMouse = [&](NSEventType type, NSPoint point) {
            NSEvent *event = [NSEvent mouseEventWithType:type
                                                location:[piano convertPoint:point toView:nil]
                                           modifierFlags:0
                                               timestamp:NSProcessInfo.processInfo.systemUptime
                                            windowNumber:self.keyPanel.windowNumber
                                                 context:nil
                                             eventNumber:1
                                              clickCount:1
                                                pressure:1];
            [NSApp postEvent:event atStart:NO];
            spin(.12);
        };
        [self command:@30];
        spin(.1);
        auto transportGeneration = generation, untouchedRevision = editor.state.audio.revision;
        Frame transportPosition = self.playhead;
        auto unchangedSelection = editor.state.selection;
        pianoMouse(NSEventTypeLeftMouseDown, NSMakePoint(5.5 * piano.bounds.size.width / 7, 68));
        // A cold HAL start may finish after the event-pump deadline; wait for its first buffer.
        for (int i = 0; referenceTone && referenceTone->renderedFrames() == 0 && i < 100; ++i)
            spin(.01);
        check(piano.pressedNote == 9 && referenceTone && referenceTone->note() == 9 &&
                  self.referenceEngine.running && referenceTone->renderedFrames() > 0,
              "mouse-down A key starts the real reference audio render callback");
        check(self.playing && generation == transportGeneration &&
                  self.playhead > transportPosition,
              "reference keyboard plays alongside audio without restarting transport");
        check(editor.state.audio.revision == untouchedRevision &&
                  editor.state.selection.begin == unchangedSelection.begin &&
                  editor.state.selection.end == unchangedSelection.end,
              "reference notes never edit audio, Key or selected range");
        AudioDeviceID actualReferenceDevice = 0;
        UInt32 referenceDeviceSize = sizeof(actualReferenceDevice);
        audioCheck(AudioUnitGetProperty(self.referenceEngine.outputNode.audioUnit,
                                        kAudioOutputUnitProperty_CurrentDevice,
                                        kAudioUnitScope_Global, 0, &actualReferenceDevice,
                                        &referenceDeviceSize),
                   "read reference output");
        auto refMap = resolveRoute(outputRoute, false).map;
        std::vector<SInt32> actualRefMap(refMap.size());
        UInt32 refMapSize = UInt32(actualRefMap.size() * sizeof(SInt32));
        audioCheck(AudioUnitGetProperty(self.referenceEngine.outputNode.audioUnit,
                                        kAudioOutputUnitProperty_ChannelMap, kAudioUnitScope_Output,
                                        0, actualRefMap.data(), &refMapSize),
                   "read reference channels");
        check(actualReferenceDevice == resolveRoute(outputRoute, false).device.id &&
                  actualRefMap == refMap,
              "reference keyboard uses configured output device and hardware channels");
        snapshotPanel(self.keyPanel, @"key-piano-playing.png");
        pianoMouse(NSEventTypeLeftMouseDragged, NSMakePoint(piano.bounds.size.width / 7, 30));
        check(referenceTone->note() == 1, "dragging onto black key changes reference note");
        pianoMouse(NSEventTypeLeftMouseUp, NSMakePoint(-30, 100));
        check(piano.pressedNote == -1 && referenceTone->note() == -1,
              "mouse-up outside keyboard releases tone");
        spin(.35);
        check(!self.referenceEngine.running && self.playing,
              "released reference engine idles without stopping track");
        pianoMouse(NSEventTypeLeftMouseDown, NSMakePoint(12, 65));
        [self.keyPanel close];
        spin(.35);
        check(referenceTone->note() == -1 && !self.referenceEngine.running,
              "closing Key window releases any held note");
        [self stop];
        [self showKeyAnalysis];
        pianoMouse(NSEventTypeLeftMouseDown, NSMakePoint(12, 65));
        [self applicationDidResignActive:
                  [NSNotification notificationWithName:NSApplicationDidResignActiveNotification
                                                object:NSApp]];
        spin(.35);
        check(referenceTone->note() == -1 && !self.referenceEngine.running,
              "application deactivation releases any held note");
        [self.keyPanel makeKeyAndOrderFront:nil];

        [self command:@46];
        check(!self.keyPanel.visible && self.pitchPanel.visible,
              "Key floating window does not cover transpose sheet");
        [self cancelTranspose:nil];
        check(self.keyPanel.visible, "closing transpose returns to Key floating window");
        [self.keyPanel makeFirstResponder:nil];
        [self.keyApply performClick:nil];
        editor.load(demo());
        [self refresh];
        waitKey();
        check(!editor.state.audio.keys.analysed,
              "analysis of previous audio never overwrites newly loaded audio");
        [self.keyPanel close];
        editor.state.audio.keys.analysed = true;
        editor.state.audio.keys.regions = {{{0, 432000}, {0, false}, 1, true, 9001},
                                           {{432000, 864000}, {7, false}, 1, true, 9002}};
        [self select:{0, 432000}];
        [self command:@46];
        [self.pitchPanel makeFirstResponder:nil];
        [self.pitchMode selectItemAtIndex:1];
        self.pitchSource.stringValue = @"C major";
        self.pitchTarget.stringValue = @"D major";
        [self updatePitchSummary];
        check([self currentPitchPlan][0].semitones == 2 &&
                  [self.pitchStatus.stringValue containsString:@"+2"],
              "target Key shows computed semitone shift");
        self.pitchTarget.stringValue = @"D minor";
        [self updatePitchSummary];
        check(!self.pitchApply.enabled, "major-minor conversion is blocked before execution");
        self.pitchTarget.stringValue = @"D major";
        [self.pitchScope selectItemAtIndex:1];
        [self.pitchMode selectItemAtIndex:2];
        [self updatePitchSummary];
        auto normPlan = [self currentPitchPlan];
        check(normPlan.size() == 2 && normPlan[0].semitones == 2 && normPlan[1].semitones == -5,
              "independent normalize option computes per-region shifts");
        snapshotPanel(self.pitchPanel, @"target-key-transpose.png");
        uint64_t beforeKeyPitch = editor.state.audio.revision;
        [self.pitchApply performClick:nil];
        waitPitch();
        check(editor.state.audio.frames() == 864000 &&
                  editor.state.audio.keys.regions[0].key == MusicalKey{2, false} &&
                  editor.state.audio.keys.regions[1].key == MusicalKey{2, false},
              "Execute transposition applies target keys without time stretch");
        [self command:@20];
        check(editor.state.audio.revision == beforeKeyPitch &&
                  editor.state.audio.keys.regions[1].key == MusicalKey{7, false},
              "one UI undo restores multi-region pitch and original keys");
        for (int i = 0; self.scanningPlugins && i < 500; ++i)
            spin(.02);
        check(!self.scanningPlugins && self.pluginsMenu.numberOfItems == 8,
              "Plugins menu contains searchable list, AU, VST3, VST2 and refresh");
        bool validInventory = true;
        for (NSDictionary *row in self.installedPlugins)
            validInventory &= [row[@"name"] length] > 0 && [row[@"format"] length] > 0;
        check(validInventory, "plugin inventory contains names and formats");
        std::cout << "PLUGIN_INVENTORY total=" << self.installedPlugins.count << std::endl;
        NSString *pluginRoot = [self.renderPath.stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"plugin-fixtures"];
        for (NSString *ext in @[ @"component", @"vst", @"vst3" ]) {
            NSString *contents = [pluginRoot
                stringByAppendingPathComponent:[NSString
                                                   stringWithFormat:@"Nested/Test.%@/Contents",
                                                                    ext]];
            [[NSFileManager defaultManager] createDirectoryAtPath:contents
                                      withIntermediateDirectories:YES
                                                       attributes:nil
                                                            error:nil];
            [@{@"CFBundleName" : @"Test Fixture", @"CFBundleShortVersionString" : @"1.2"}
                writeToFile:[contents stringByAppendingPathComponent:@"Info.plist"]
                 atomically:YES];
        }
        auto fixtures = pluginInventory(@[ pluginRoot, pluginRoot ], false);
        check(fixtures.count == 3,
              "AU/VST2/VST3 bundle discovery deduplicates repeated roots without loading binaries");
        [[NSFileManager defaultManager] removeItemAtPath:pluginRoot error:nil];
        // Parallel processing uses the actual player and streaming DSP, with monitoring muted.
        editor.load(demo());
        [self select:{48000, 240000}];
        [self refresh];
        NSMenuItem *parallelItem = [[NSApp.mainMenu itemWithTitle:@"工具"].submenu itemWithTag:48];
        check(parallelItem && [parallelItem.title isEqualToString:@"分路处理…"] &&
                  [self validateMenuItem:parallelItem],
              "parallel processing menu entry");
        uint64_t parallelOriginal = editor.state.audio.revision;
        [self command:@48];
        check(self.parallelPanel.visible && self.panelOpen && parallelRange.begin == 48000 &&
                  parallelRange.end == 240000,
              "parallel panel targets selected audio");
        check(self.root.saveButtons.count == 3 && ![self.parallelEffect itemAtIndex:2].enabled,
              "three save actions stay unchanged and future effects are clearly unavailable");
        auto scrollBlend = [&](bool fine) {
            CGEventRef cg = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, 1);
            CGEventSetFlags(cg, fine ? kCGEventFlagMaskShift : 0);
            NSEvent *event = [NSEvent eventWithCGEvent:cg];
            CFRelease(cg);
            [self.blendKnob scrollWheel:event];
        };
        scrollBlend(false);
        check(std::abs(self.blendKnob.value - .51) < 1e-9, "blend wheel changes one percent");
        scrollBlend(true);
        check(std::abs(self.blendKnob.value - .511) < 1e-9,
              "Shift wheel fine tunes one tenth percent");
        [self.parallelPanel makeFirstResponder:nil];
        self.parallelMixField.stringValue = @"50";
        [self parallelChanged:self.parallelMixField];
        self.compressorFields[1].stringValue = @"0.5";
        [self parallelChanged:self.compressorFields[1]];
        check(!self.parallelApply.enabled && !self.parallelAuditions[0].enabled,
              "invalid compressor ratio blocks apply and preview");
        self.compressorFields[1].stringValue = @"4";
        [self parallelChanged:self.compressorFields[1]];
        auto waitParallel = [&] {
            for (int i = 0; self.busy && i < 1000; ++i)
                spin(.01);
            check(!self.busy, "parallel worker completes");
        };
        [self.parallelAuditions[0] performClick:nil];
        waitParallel();
        spin(.12);
        check(self.playing && self.previewing && bool(parallelPreview) && self.parallelMode == 0,
              "actual A audition starts without applying audio");
        uint64_t previewGeneration = generation;
        auto liveProcessor = parallelPreview;
        [self.parallelAuditions[1] performClick:nil];
        spin(.12);
        check(self.playing && generation == previewGeneration && parallelPreview == liveProcessor &&
                  self.parallelMode == 1,
              "A to B audition switches without restarting playback");
        check(self.parallelGRBar.reduction > 0 &&
                  [self.parallelReduction.stringValue containsString:@"dB"],
              "compression meter shows measured gain reduction while playing");
        [self.parallelAuditions[2] performClick:nil];
        scrollBlend(false);
        self.parallelOutputSlider.doubleValue = 3;
        [self parallelChanged:self.parallelOutputSlider];
        spin(.1);
        check(self.playing && generation == previewGeneration &&
                  self.parallelOutputField.doubleValue == 3 &&
                  editor.state.audio.revision == parallelOriginal,
              "live mix and independent output changes leave editor audio unchanged");
        snapshotPanel(self.parallelPanel, @"parallel-processing.png");
        [self.parallelStop performClick:nil];
        check(!self.playing && !parallelPreview && self.parallelPanel.visible,
              "separate stop leaves parallel panel open");
        auto expectedParallel =
            parallelProcess(parallelSource, parallelRange, [self readParallelSettings]);
        [self.parallelApply performClick:nil];
        waitParallel();
        check(!self.parallelPanel && !self.panelOpen &&
                  editor.state.audio.samples({0, editor.state.audio.frames()}) ==
                      expectedParallel.samples({0, expectedParallel.frames()}),
              "Apply commits exactly the reviewed parallel parameters");
        [self command:@20];
        check(editor.state.audio.revision == parallelOriginal && !editor.dirty(),
              "one UI undo restores original after parallel apply");
        [self select:{0, 0}];
        [self command:@48];
        check(parallelRange.begin == 0 && parallelRange.end == editor.state.audio.frames(),
              "no selection processes whole audio");
        self.parallelOutputField.stringValue = @"0";
        self.parallelMixField.stringValue = @"0";
        [self parallelChanged:self.parallelMixField];
        [self.parallelApply performClick:nil];
        check(!self.parallelPanel && editor.state.audio.revision == parallelOriginal,
              "dry unity Apply is a no-op");
        [self command:@48];
        self.parallelMixField.stringValue = @"100";
        [self parallelChanged:self.parallelMixField];
        [self.parallelAuditions[1] performClick:nil];
        waitParallel();
        [self cancelParallel:nil];
        spin(.05);
        check(!self.playing && !self.parallelPanel &&
                  editor.state.audio.revision == parallelOriginal,
              "cancel audition leaves original audio unchanged");
        [self command:@48];
        self.parallelMixField.stringValue = @"100";
        [self parallelChanged:self.parallelMixField];
        [self.parallelApply performClick:nil];
        [self cancelParallel:nil];
        waitParallel();
        check(!self.parallelPanel && !self.panelOpen &&
                  editor.state.audio.revision == parallelOriginal,
              "cancel in-flight parallel processing never commits later");
        // Native controls, persistent preferences, and actual HAL property readback.
        [self select:{48000, 240000}];
        auto originalGainAudio = editor.state.audio;
        auto *fade = self.root.wave.knob.fadeField;
        check(!self.root.wave.knob.hidden && NSContainsRect(self.root.wave.knob.bounds, fade.frame),
              "transition field is visible beside selection gain dial");
        auto clickView = [&](NSView *view, NSPoint point) {
            NSPoint location = [view convertPoint:point toView:nil];
            for (NSEventType type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
                auto *event = [NSEvent mouseEventWithType:type
                                                 location:location
                                            modifierFlags:0
                                                timestamp:NSProcessInfo.processInfo.systemUptime
                                             windowNumber:self.window.windowNumber
                                                  context:nil
                                              eventNumber:1
                                               clickCount:1
                                                 pressure:1];
                [NSApp postEvent:event atStart:NO];
            }
            spin(.08);
        };
        editor.adjustGain(-6);
        clickView(fade, NSMakePoint(20, 12));
        [fade selectText:nil];
        fade.currentEditor.string = @"125";
        [NSNotificationCenter.defaultCenter postNotificationName:NSControlTextDidChangeNotification
                                                          object:fade];
        check(editor.gainFadeMS == 125 && editor.pendingDB == -6 &&
                  editor.state.audio.revision == originalGainAudio.revision,
              "editing transition duration keeps gain pending");
        fade.currentEditor.string = @"oops";
        [self gainFadeChanged:fade];
        check(editor.gainFadeMS == 125, "invalid duration retains last valid value");
        fade.currentEditor.string = @"125";
        [self.window makeFirstResponder:self.root.wave];
        CGEventRef gainWheel = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, 1);
        CGEventSetFlags(gainWheel, kCGEventFlagMaskShift);
        [self.root.wave.knob scrollWheel:[NSEvent eventWithCGEvent:gainWheel]];
        CFRelease(gainWheel);
        check(std::abs(editor.pendingDB + 5.9) < 1e-9,
              "selection gain Shift wheel fine adjustment works");
        auto expectedGain = gain(originalGainAudio, editor.state.selection, editor.pendingDB, 125);
        [self command:@30];
        spin(.1);
        clickView(self.root, NSMakePoint(10, 10));
        check(editor.pendingDB == 0 && playback.revision == editor.state.audio.revision &&
                  self.playing,
              "gain commit while playing updates playback document");
        [self stop];
        check(editor.state.audio.samples({0, editor.state.audio.frames()}) ==
                  expectedGain.samples({0, expectedGain.frames()}),
              "UI commits gain using the displayed transition duration");
        [self command:@20];
        check(editor.state.audio.revision == originalGainAudio.revision,
              "custom duration gain is one undo");
        [self refresh];
        snapshot(@"gain-transition.png");
        auto oldInput = inputRoute, oldOutput = outputRoute;
        auto systemInput = defaultDevice(true), systemOutput = defaultDevice(false);
        NSMenuItem *settingsItem = [[NSApp.mainMenu itemWithTitle:@"设置"].submenu itemWithTag:62];
        check(settingsItem && [self validateMenuItem:settingsItem],
              "Settings menu exposes audio device and IO entry");
        [self command:@62];
        check(self.settingsPanel.visible && self.panelOpen, "audio IO sheet opens");
        snapshotPanel(self.settingsPanel, @"audio-settings.png");
        [self.outputMode selectItemAtIndex:1];
        [self settingsChanged:self.outputMode];
        check(!self.outputRight.enabled, "mono mode disables right output mapping");
        [self cancelAudioSettings:nil];
        check(outputRoute.channels == oldOutput.channels && !self.panelOpen,
              "settings cancel leaves applied route unchanged");
        [self command:@62];
        // Apply an explicit stable UID with swapped physical L/R when available.
        auto hardware = resolveRoute(oldOutput, false).device;
        NSInteger deviceIndex = -1;
        for (NSInteger i = 0; i < self.outputDevice.numberOfItems; ++i)
            if ([self.outputDevice.itemArray[i].representedObject isEqual:ns(hardware.uid)])
                deviceIndex = i;
        check(deviceIndex >= 0, "current hardware appears in device list");
        [self.outputDevice selectItemAtIndex:deviceIndex];
        [self settingsChanged:self.outputDevice];
        [self.outputMode selectItemAtIndex:hardware.outputs >= 2 ? 2 : 1];
        [self settingsChanged:self.outputMode];
        if (hardware.outputs >= 2) {
            [self.outputLeft selectItemAtIndex:1];
            [self.outputRight selectItemAtIndex:1];
            [self applyAudioSettings:nil];
            check(self.settingsPanel != nil && outputRoute.uid == oldOutput.uid,
                  "duplicate stereo channels reject apply without changing preference");
            [self.outputRight selectItemAtIndex:0];
        }
        [self applyAudioSettings:nil];
        check(!self.settingsPanel && outputRoute.uid == hardware.uid,
              "valid device and channels apply and persist");
        AudioRoute appliedOutput = outputRoute;
        editor.gainFadeMS = 15;
        inputRoute = {};
        outputRoute = {};
        [self loadPreferences];
        check(editor.gainFadeMS == 125 && outputRoute.uid == appliedOutput.uid &&
                  outputRoute.left == appliedOutput.left &&
                  outputRoute.right == appliedOutput.right,
              "reloading preferences restores gain duration and stable device channel routing");
        [self command:@30];
        spin(.15);
        AudioUnit outputUnit = self.engine.outputNode.audioUnit;
        AudioDeviceID actualDevice = 0;
        UInt32 deviceSize = sizeof(actualDevice);
        audioCheck(AudioUnitGetProperty(outputUnit, kAudioOutputUnitProperty_CurrentDevice,
                                        kAudioUnitScope_Global, 0, &actualDevice, &deviceSize),
                   "read output device");
        auto expectedMap = resolveRoute(outputRoute, false).map;
        std::vector<SInt32> actualMap(expectedMap.size());
        UInt32 mapSize = UInt32(actualMap.size() * sizeof(SInt32));
        audioCheck(AudioUnitGetProperty(outputUnit, kAudioOutputUnitProperty_ChannelMap,
                                        kAudioUnitScope_Output, 0, actualMap.data(), &mapSize),
                   "read output channel map");
        check(self.playing && actualDevice == hardware.id && actualMap == expectedMap,
              "running output unit uses selected device and physical channel map");
        [self stop];
        check(defaultDevice(true) == systemInput && defaultDevice(false) == systemOutput,
              "per-app routing never changes macOS default devices");
        inputRoute = oldInput;
        outputRoute = oldOutput;
        editor.gainFadeMS = 15;
        [self savePreferences];
        [self configureOutput:outputRoute];
        editor.load(Document());
        check(![self validateMenuItem:parallelItem], "empty document disables parallel processing");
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
        std::cerr << "UI state: active=" << bool(NSApp.active)
                  << " keyPanelVisible=" << bool(self.keyPanel.visible)
                  << " playing=" << bool(self.playing) << " playhead=" << self.playhead
                  << " pianoNote=" << self.keyPiano.pressedNote
                  << " referenceNote=" << (referenceTone ? referenceTone->note() : -2)
                  << " referenceFrames=" << (referenceTone ? referenceTone->renderedFrames() : 0)
                  << " keyStatus=" << str(self.keyStatus.stringValue) << std::endl;
        [self stop];
        std::exit(1);
    }
}
@end
