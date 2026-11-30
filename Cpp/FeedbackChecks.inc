#include <iostream>
// Only the five feedback flows; audio monitoring is muted and notes are isolated.
@interface SKBoundaryCursorProbe : SKKeyLane
@property NSInteger horizontalCursorRects;
@end
@implementation SKBoundaryCursorProbe
- (void)addCursorRect:(NSRect)rect cursor:(NSCursor *)cursor {
    if (cursor == NSCursor.resizeLeftRightCursor && rect.size.width == 12)
        ++self.horizontalCursorRects;
    [super addCursorRect:rect cursor:cursor];
}
@end
@implementation SKApp (FeedbackChecks)
- (void)runFeedbackChecks {
    int count = 0;
    auto check = [&](bool pass, const char *name) {
        if (!pass)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
    };
    auto pump = [](double seconds) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (end.timeIntervalSinceNow > 0) {
            NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                                   inMode:NSDefaultRunLoopMode
                                                  dequeue:YES];
            if (event)
                [NSApp sendEvent:event];
        }
    };
    auto mouse = [&](NSView *view, NSPoint point, NSEventType type) {
        return [NSEvent mouseEventWithType:type
                                  location:[view convertPoint:point toView:nil]
                             modifierFlags:0
                                 timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:view.window.windowNumber
                                   context:nil
                               eventNumber:1
                                clickCount:1
                                  pressure:1];
    };
    auto snapshot = [&](NSView *view, NSString *name) {
        pump(.08);
        [view layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[[self.renderPath stringByDeletingLastPathComponent]
                                  stringByAppendingPathComponent:name]
                   atomically:YES],
              str(name).c_str());
    };
    try {
        self.muted = YES;
        check(self.renderPath && notesStore, "isolated feedback check storage");
        for (int i = 0; self.scanningPlugins && i < 500; ++i)
            pump(.01);
        check(!self.scanningPlugins &&
                  self.pluginsMenu.itemArray.firstObject.action == @selector(showPluginList:),
              "Plugins menu starts with searchable list entry");
        self.installedPlugins = @[
            @{
                @"name" : @"Studio Compressor",
                @"format" : @"AU",
                @"version" : @"1.0",
                @"identifier" : @"example.compressor.au"
            },
            @{
                @"name" : @"Studio Compressor",
                @"format" : @"VST3",
                @"version" : @"1.0",
                @"identifier" : @"example.compressor.vst3"
            },
            @{
                @"name" : @"房间混响",
                @"format" : @"VST",
                @"version" : @"2.0",
                @"identifier" : @"example.room"
            }
        ];
        [self showPluginList:nil];
        check(self.pluginBrowser.table.numberOfRows == 3, "plugin list shows all formats");
        self.pluginBrowser.search.stringValue = @"COMP vst3";
        [self.pluginBrowser.search sendAction:self.pluginBrowser.search.action
                                           to:self.pluginBrowser];
        check(self.pluginBrowser.visibleRows.count == 1 &&
                  [self.pluginBrowser.visibleRows[0][@"format"] isEqualToString:@"VST3"],
              "search combines name and format without case sensitivity");
        self.pluginBrowser.search.stringValue = @"VST2 混响";
        [self.pluginBrowser filterPlugins:nil];
        check(self.pluginBrowser.visibleRows.count == 1, "search handles Chinese and VST2 label");
        self.pluginBrowser.search.stringValue = @"no-such-plugin";
        [self.pluginBrowser filterPlugins:nil];
        check(self.pluginBrowser.table.numberOfRows == 0, "unmatched search has no stale rows");
        self.pluginBrowser.search.stringValue = @"";
        [self.pluginBrowser filterPlugins:nil];
        snapshot(self.pluginBrowser, @"searchable-plugins.png");
        Frame previousFrames = editor.state.audio.frames();
        [self closeDocument:nil];
        check(!self.pluginPanel.visible && editor.state.audio.frames() == previousFrames,
              "close command on plugin panel closes only that panel");
        if ([NSProcessInfo.processInfo.arguments containsObject:@"--plugin-checks"]) {
            std::cout << "Plugin checks: " << count << ", failures: 0" << std::endl;
            std::exit(0);
        }
        [self.window makeKeyAndOrderFront:nil];
        [self showNotes];
        self.notesText.string = @"点击别处也要保存这段中文";
        [self dismissNotesForEvent:mouse(self.notesOverlay, NSMakePoint(30, 90),
                                         NSEventTypeLeftMouseDown)];
        check(!self.notesOverlay.hidden, "click inside notes keeps them open");
        NSEvent *outside = mouse(self.root, NSMakePoint(30, 55), NSEventTypeLeftMouseDown);
        [NSApp postEvent:outside atStart:NO];
        [NSApp postEvent:mouse(self.root, NSMakePoint(30, 55), NSEventTypeLeftMouseUp) atStart:NO];
        pump(.08);
        check(self.notesOverlay.hidden && notesStore->body == "点击别处也要保存这段中文",
              "outside native mouse event saves and dismisses notes");
        [self showNotes];
        [self dismissNotesForEvent:mouse(self.root.notes, NSMakePoint(8, 8),
                                         NSEventTypeLeftMouseDown)];
        [self command:@70];
        check(self.notesOverlay.hidden, "exclamation toggle does not close then reopen notes");
        [self showNotes];
        [self applicationDidResignActive:nil];
        check(self.notesOverlay.hidden, "switching to another application dismisses notes");

        std::vector<float> samples(7 * 48000 * 2);
        for (size_t i = 0; i < samples.size(); i += 2) {
            samples[i] = .4f;
            samples[i + 1] = -.2f;
        }
        Document fixture = Document::from(48000, 2, samples);
        fixture.keys.analysed = true;
        fixture.keys.regions = {{{0, 96000}, {0, false}, .9, false, 1001},
                                {{96000, 192000}, {5, false}, .2, false, 1002},
                                {{192000, 336000}, {7, false}, .9, true, 1003}};
        editor.load(fixture);
        [self refresh];
        [self.root layoutSubtreeIfNeeded];
        check(![keyColor({0, false}) isEqual:keyColor({5, false})] &&
                  [keyColor({5, false}) isEqual:keyColor({5, false})] &&
                  ![keyColor({9, false}) isEqual:keyColor({6, true})],
              "different full Keys have different stable colors, including relative minor");
        SKBoundaryCursorProbe *probe =
            [[SKBoundaryCursorProbe alloc] initWithFrame:self.root.keyLane.frame];
        probe.owner = self;
        [self.root addSubview:probe];
        [probe resetCursorRects];
        double boundaryX = [self.root.wave xAt:96000];
        check(probe.horizontalCursorRects == 2 &&
                  [probe boundaryAt:NSMakePoint(boundaryX - 5, 16)] == 0 &&
                  [probe boundaryAt:NSMakePoint(boundaryX + 5, 16)] == 0,
              "shared boundaries expose resize cursor and hit area on both sides");
        [probe removeFromSuperview];
        auto dragBoundary = [&](Frame from, Frame to) {
            SKKeyLane *lane = self.root.keyLane;
            [lane mouseDown:mouse(lane, NSMakePoint([self.root.wave xAt:from], 16),
                                  NSEventTypeLeftMouseDown)];
            [lane mouseDragged:mouse(lane, NSMakePoint([self.root.wave xAt:to], 16),
                                     NSEventTypeLeftMouseDragged)];
            [lane mouseUp:mouse(lane, NSMakePoint([self.root.wave xAt:to], 16),
                                NSEventTypeLeftMouseUp)];
        };
        self.loop = YES;
        dragBoundary(96000, 144000);
        auto &regions = editor.state.audio.keys.regions;
        check(regions.size() == 3 && std::abs(regions[0].range.end - 144000) <= 1 &&
                  regions[0].range.end == regions[1].range.begin &&
                  regions[1].range.end == 192000 && regions[0].id == 1001 && regions[1].id == 1002,
              "drag moves the shared split without extra regions, overlap or gaps");
        check(self.playing && self.previewing && playRange.begin == regions[0].range.end &&
                  playRange.size() == 48000,
              "release starts exactly one second after the split even with loop enabled");
        auto rendered = playback.samples(playRange);
        size_t fadeStart = size_t(48000 - 4800) * 2;
        check(rendered[fadeStart - 2] == .4f && rendered[fadeStart] == .4f &&
                  std::abs(rendered[fadeStart + 2400 * 2] - .2f) < .0001f &&
                  rendered[rendered.size() - 2] == 0 && rendered.back() == 0,
              "preview last 100 ms fades both channels to zero");
        check(editor.state.audio.samples({0, fixture.frames()}) == samples,
              "boundary preview never writes its fade into document audio");
        for (int i = 0; self.playing && i < 300; ++i)
            pump(.01);
        check(!self.playing, "boundary audition stops instead of looping");
        dragBoundary(regions[0].range.end, 72000);
        check(editor.state.audio.keys.regions.size() == 3 &&
                  std::abs(editor.state.audio.keys.regions[1].range.begin - 72000) <= 1,
              "dragging back expands the neighbor instead of leaving a sliver");
        [self stop];
        editor.undo();
        check(std::abs(editor.state.audio.keys.regions[0].range.end - 144000) <= 1,
              "one boundary adjustment is one undo");
        Document edge = fixture;
        moveSharedKeyBoundary(edge, 1001, 999999);
        check(edge.keys.regions[0].range.end == 191999 && edge.keys.regions[1].range.size() == 1,
              "boundary stays inside its two adjacent regions");
        Range shortRange{fixture.frames() - 2400, fixture.frames()};
        auto tail = keyBoundaryPreview(fixture, shortRange).samples(shortRange);
        check(tail.front() == .4f && tail[tail.size() - 2] == 0,
              "short remainder uses a bounded fade without exceeding the audio");
        [self refresh];
        snapshot(self.root, @"key-colors-boundary.png");

        [self.window makeKeyAndOrderFront:nil];
        [self.window makeFirstResponder:self.root.wave];
        editor.adjustGain(2);
        editor.flushGain();
        auto beforeClose = editor.state.audio.samples({0, editor.state.audio.frames()});
        dispatch_async(dispatch_get_main_queue(), ^{
            [NSApp stopModalWithCode:NSAlertSecondButtonReturn];
        });
        [self closeDocument:nil];
        check(editor.dirty() &&
                  editor.state.audio.samples({0, editor.state.audio.frames()}) == beforeClose,
              "canceling the unsaved-changes prompt preserves the current file");
        editor.saved = editor.state.audio.revision;
        NSEvent *closeKey = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                             location:NSZeroPoint
                                        modifierFlags:NSEventModifierFlagCommand
                                            timestamp:NSProcessInfo.processInfo.systemUptime
                                         windowNumber:self.window.windowNumber
                                              context:nil
                                           characters:@"w"
                          charactersIgnoringModifiers:@"w"
                                            isARepeat:NO
                                              keyCode:13];
        check([NSApp.mainMenu performKeyEquivalent:closeKey] && self.window.visible &&
                  !editor.state.audio.frames() && !source && !editor.canUndo() && !self.allowQuit,
              "Cmd W closes the document and leaves the editor window usable");
        check(self.window.firstResponder == self.root.wave && [self canEdit],
              "empty editor is ready for the next file");
        std::cout << "Feedback checks: " << count << ", failures: 0" << std::endl;
        std::exit(0);
    } catch (const std::exception &e) {
        std::cerr << "Feedback check failed after " << count << ": " << e.what() << std::endl;
        [self stop];
        std::exit(1);
    }
}
@end
