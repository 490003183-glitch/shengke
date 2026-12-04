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
- (void)runSelectionEdgeChecks {
    auto check = [](bool pass, const char *message) {
        if (!pass) throw std::runtime_error(message);
        std::cout << "PASS " << message << std::endl;
    };
    auto wait = [](auto ready) {
        NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:12];
        while (!ready() && limit.timeIntervalSinceNow > 0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.015]];
        if (!ready()) throw std::runtime_error("UI operation timed out");
    };
    try {
        NSString *dir = self.renderPath.stringByDeletingLastPathComponent;
        NSURL *url = [NSURL fileURLWithPath:[dir stringByAppendingPathComponent:@"input.mp4"]];
        NSData *original = [NSData dataWithContentsOfURL:url];
        [self loadURL:url];
        wait([&]{ return !self.busy; });
        Frame n = editor.state.audio.frames();
        check(n && editor.state.audio.rate == 48000, "open the 48 kHz stereo fixture");
        auto rev = editor.state.audio.revision;
        self.root.units.selectedSegment = 1;
        SKWave *w = self.root.wave;
        [self.root layoutSubtreeIfNeeded];
        const double y = [w volumeY:0 lane:1];
        auto mouse = [&](NSEventType type, double x, double offsetY = 0, NSEventModifierFlags flags = 0) {
            return [NSEvent mouseEventWithType:type location:[w convertPoint:NSMakePoint(x,y+offsetY) toView:nil]
                modifierFlags:flags timestamp:0 windowNumber:self.window.windowNumber context:nil
                eventNumber:1 clickCount:1 pressure:1];
        };
        auto matches = [&](Frame a, Frame b) {
            return editor.state.selection.begin == a && editor.state.selection.end == b &&
                   self.root.timeFields[0].stringValue.longLongValue == a && self.root.timeFields[1].stringValue.longLongValue == b &&
                   self.root.timeFields[2].stringValue.longLongValue == b-a;
        };
        auto x = [&](Frame f){ return [w xAt:f]; };
        [w mouseDown:mouse(NSEventTypeLeftMouseDown,x(n/4),-22)];
        [w mouseDragged:mouse(NSEventTypeLeftMouseDragged,x(3*n/4),-22)];
        [w mouseUp:mouse(NSEventTypeLeftMouseUp,x(3*n/4),-22)];
        check(matches(n/4,3*n/4), "create an ordinary range");
        [w mouseMoved:mouse(NSEventTypeMouseMoved,x(n/4)+4)];
        check(NSCursor.currentCursor == NSCursor.resizeLeftRightCursor, "edge wins over lower channel gain line");
        [w mouseMoved:mouse(NSEventTypeMouseMoved,x(n/4),0,NSEventModifierFlagOption)];
        check(NSCursor.currentCursor == automationEraserCursor(), "Option still selects the eraser");
        self.muted = YES;
        [self playFrom:n/4 range:editor.state.selection document:editor.state.audio preview:NO];
        auto session = generation;
        [w mouseDown:mouse(NSEventTypeLeftMouseDown,x(n/4)+4)];
        check(matches(n/4,3*n/4), "grabbing within tolerance does not move a boundary");
        [w mouseDragged:mouse(NSEventTypeLeftMouseDragged,x(n/8)+4)];
        check(matches(n/8,3*n/4), "left drag updates all three inspector fields before mouse-up");
        [w mouseUp:mouse(NSEventTypeLeftMouseUp,x(n/8)+4)];
        [w mouseDown:mouse(NSEventTypeLeftMouseDown,x(3*n/4))];
        [w mouseDragged:mouse(NSEventTypeLeftMouseDragged,x(n/2))];
        [w mouseUp:mouse(NSEventTypeLeftMouseUp,x(n/2))];
        check(matches(n/8,n/2) && self.playing && session == generation &&
              editor.state.audio.revision == rev && editor.state.volume.points.empty(),
              "right drag keeps the left fixed and does not interrupt playback or edit samples");
        [self stop];
        NSButton *play = [NSButton new]; play.tag = 30;
        [self command:play];
        check(self.playing && playRange.begin == n/8 && playRange.end == n/2, "next audition uses adjusted range");
        [self stop];
        editor.viewStart = n/4; editor.viewLength = n/2; [self refresh];
        check(![w selectionEdgeAt:NSMakePoint([w left],y)], "offscreen boundary is not pinned to viewport");
        [w mouseDown:mouse(NSEventTypeLeftMouseDown,x(n/2))];
        [w mouseDragged:mouse(NSEventTypeLeftMouseDragged,x(0))];
        [w mouseUp:mouse(NSEventTypeLeftMouseUp,x(0))];
        check(matches(n/8,n/8+1), "crossing the anchor preserves one sample and the fixed endpoint");
        editor.fit(); [self select:{n/4,3*n/4}];
        [w mouseDown:mouse(NSEventTypeLeftMouseDown,x(n/2),-22)];
        check(w.exportCandidate, "interior remains available for drag-out");
        [w mouseUp:mouse(NSEventTypeLeftMouseUp,x(n/2),-22)];

        [self saveCopy]; wait([&]{return self.savePanel && self.window.attachedSheet;});
        check(self.outputRatePicker.selectedItem.tag == 48000 && self.outputRatePicker.numberOfItems == 4,
              "copy panel defaults to source rate and offers 32, 44.1, 48 and 96 kHz");
        for (int rate : {32000,44100,96000}) {
            [self.outputRatePicker selectItemWithTag:rate];
            [self copyRateChanged:self.outputRatePicker];
            check(!formats.empty() && std::all_of(formats.begin(),formats.end(),[&](auto &e) {
                return e.format.mSampleRate == rate;
            }), "format choices follow output rate");
        }
        auto wav = std::find_if(formats.begin(),formats.end(),[](auto &e) {
            return e.container == kAudioFileWAVEType && e.bits == 24;
        });
        check(wav != formats.end(), "24-bit WAV available at 96 kHz");
        [self.formatPicker.menu performActionForItemAtIndex:wav-formats.begin()];
        [NSData.data writeToFile:[dir stringByAppendingPathComponent:@"ready-to-save"] atomically:YES];
        wait([&]{return !self.savePanel && !self.busy;});
        auto copy = readAudio(std::filesystem::path(str(dir)) / "input-副本.wav");
        check(copy.rate == 96000 && copy.channels == 2 && copy.frames() == n*2 &&
              std::abs(copy.peak({30000,60000},0).high-editor.state.audio.peak({15000,30000},0).high) < .003 &&
              [original isEqualToData:[NSData dataWithContentsOfURL:url]], "save and read 96 kHz stereo with original duration, level and source intact");
        // Drag-out shares the sample-rate converter but has its own format and edge fades.
        auto clip = exportClip(copy,{0,9600});
        check(clip.rate == 48000 && clip.channels == 2 && clip.frames() == 4800 &&
              clip.samples({0,1})[0] == 0 && clip.samples({4799,4800})[1] == 0,
              "drag-out keeps 48 kHz stereo duration and edge fades");
        [self saveCopy]; wait([&]{return self.savePanel && self.window.attachedSheet;});
        check(self.outputRatePicker.selectedItem.tag == 48000, "next copy again defaults to source rate");
        [self.savePanel cancel:nil];
        wait([&]{return !self.savePanel;});
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "Selection and copy check failed: " << e.what() << std::endl;
        std::exit(1);
    }
}
- (void)runTrackFeedbackChecks {
    auto check = [](bool pass, const char *name) {
        if (!pass) throw std::runtime_error(name);
        std::cout << "PASS " << name << std::endl;
    };
    auto wait = [](auto ready) {
        NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:10];
        while (!ready() && limit.timeIntervalSinceNow > 0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.015]];
        if (!ready()) throw std::runtime_error("UI operation timed out");
    };
    auto mouse = [&](NSView *v, NSPoint p, NSEventType type, NSEventModifierFlags flags = 0) {
        return [NSEvent mouseEventWithType:type location:[v convertPoint:p toView:nil]
            modifierFlags:flags timestamp:0 windowNumber:self.window.windowNumber context:nil
            eventNumber:1 clickCount:1 pressure:1];
    };
    auto key = [&](NSString *letter) {
        NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
            timestamp:0 windowNumber:self.window.windowNumber context:nil characters:letter
            charactersIgnoringModifiers:letter isARepeat:NO keyCode:[letter isEqual:@"g"] ? 5 : 4];
        [NSApp sendEvent:e];
    };
    try {
        NSString *dir = self.renderPath.stringByDeletingLastPathComponent;
        NSURL *url = [NSURL fileURLWithPath:[dir stringByAppendingPathComponent:@"input.mp4"]];
        NSData *original = [NSData dataWithContentsOfURL:url];
        [self loadURL:url];
        wait([&] { return !self.busy; });
        check(source && editor.state.audio.channels == 2 && editor.state.audio.rate == 48000 &&
              source->encoding.container == kAudioFileMPEG4Type, "open stereo audio from a video MP4");
        Frame n = editor.state.audio.frames();
        editor.select({0,n});
        editor.apply(Effect::Gain, -6);
        auto expected = editor.state.audio;
        [self refresh];
        [self.root.saveButtons[1] performClick:nil];
        wait([&] { return self.window.attachedSheet && self.savePanel; });
        [self.formatPicker.menu update];
        for (NSMenuItem *item in self.formatPicker.itemArray)
            check(item.enabled, str(item.title).c_str());
        auto pick = [&](AudioFileTypeID type, int bits) {
            auto it = std::find_if(formats.begin(), formats.end(), [&](const auto &enc) {
                return enc.container == type && (!bits || enc.bits == bits);
            });
            check(it != formats.end(), "requested encoder is offered");
            NSInteger index = it - formats.begin();
            [self.formatPicker.menu performActionForItemAtIndex:index];
            check(self.formatPicker.indexOfSelectedItem == index &&
                  [self.savePanel.nameFieldStringValue.pathExtension isEqual:ns(it->extension())],
                  "native popup action selects encoder and changes suffix");
        };
        pick(kAudioFileMP3Type, 0);
        pick(kAudioFileWAVEType, 24);
        // A remote macOS save panel requires the actual Save button to be pressed.
        [NSData.data writeToFile:[dir stringByAppendingPathComponent:@"ready-to-save"] atomically:YES];
        wait([&] { return !self.savePanel && !self.busy; });
        auto path = std::filesystem::path(str(dir)) / "input-副本.wav";
        auto back = readAudio(path);
        auto enc = Encoding::inspect(path);
        check(back.frames() == n && back.channels == 2 && back.rate == 48000 && enc.bits == 24 &&
              std::abs(back.peak({0,n},0).high - expected.peak({0,n},0).high) < 1e-6 &&
              [original isEqualToData:[NSData dataWithContentsOfURL:url]],
              "saved WAV matches edited audio and original video bytes remain intact");
        [self saveCopy];
        [self.savePanel cancel:nil];
        wait([&] { return !self.savePanel; });
        check([self canEdit] && editor.state.audio.revision == expected.revision,
              "cancel a second save and continue editing");

        self.muted = YES;
        editor.select({n/4, 3*n/4});
        [self.window makeFirstResponder:self.root.wave];
        [self playFrom:n/4 range:{0,n} document:expected preview:NO];
        auto session = generation;
        key(@"g"); key(@"g");
        check(editor.viewLength == n/4. && editor.state.audio.revision == expected.revision &&
              editor.state.selection.begin == n/4 && editor.state.selection.end == 3*n/4 &&
              self.playing && generation == session, "G zooms with a selection and playback continues");
        key(@"h"); key(@"h");
        check(editor.viewLength == n && generation == session, "H zooms back to the full main track");
        [self stop];
        [self select:{0,0}];
        [self.root layoutSubtreeIfNeeded];
        SKWave *wave = self.root.wave;
        NSPoint point = NSMakePoint([wave xAt:n/2], [wave volumeY:0 lane:1]);
        [wave mouseMoved:mouse(wave, point, NSEventTypeMouseMoved)];
        NSCursor *pencil = NSCursor.currentCursor;
        check(pencil == automationPencilCursor(), "lower stereo automation line shows pencil");
        [wave mouseDown:mouse(wave, point, NSEventTypeLeftMouseDown)];
        [wave mouseUp:mouse(wave, point, NSEventTypeLeftMouseUp)];
        wait([&] { return !self.volumeCommitPending; });
        check(editor.state.volume.points.size() == 1, "single click on line adds a node");
        [wave mouseMoved:mouse(wave, point, NSEventTypeMouseMoved, NSEventModifierFlagOption)];
        check(NSCursor.currentCursor == automationEraserCursor(), "Option over the point shows eraser");
        [wave mouseMoved:mouse(wave, NSMakePoint(point.x, point.y-25), NSEventTypeMouseMoved)];
        check(NSCursor.currentCursor == NSCursor.IBeamCursor, "away from the line restores selection cursor");

        [self showParallel];
        [self.root layoutSubtreeIfNeeded];
        SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[0];
        double length = branchViewLength;
        key(@"g");
        check(branchViewLength == length/2 && editor.viewLength == n, "G zooms only split-track timelines");
        key(@"h");
        check(branchViewLength == length, "H restores split-track timelines");
        point = NSMakePoint([row.canvas xAt:n/2], [row.canvas yAt:0]);
        [row.canvas mouseMoved:mouse(row.canvas, point, NSEventTypeMouseMoved)];
        check(NSCursor.currentCursor == pencil, "split-track automation line uses the same pencil");
        [row.gain selectText:nil];
        key(@"g"); key(@"h");
        check([row.gain.currentEditor.string isEqual:@"gh"] && branchViewLength == length,
              "typing G and H in a field does not zoom");
        [self cancelParallel:nil];
        std::cout << "TRACK FEEDBACK CHECKS PASSED" << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "TRACK FEEDBACK FAIL: " << e.what() << std::endl;
        std::exit(1);
    }
}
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
        NSArray *systemPlugins = self.installedPlugins;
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
            NSButton *insert = [NSButton buttonWithTitle:@"插入" target:nil action:nil];
            SKPluginBrowser *picker = [[SKPluginBrowser alloc] initWithOwner:self insertButton:insert];
            picker.rows = @[
                @{@"name":@"Supertone: Clear", @"format":@"AU", @"identifier":@"aufx/cler/Sptn"},
                @{@"name":@"Clear", @"format":@"VST3", @"identifier":@"example.clear"},
                @{@"name":@"Clear Keys", @"format":@"AU", @"identifier":@"aumu/test/Test"},
                @{@"name":@"Clear", @"format":@"VST", @"identifier":@"legacy"}
            ];
            picker.search.stringValue = @"clear";
            [picker filterPlugins:nil];
            check(picker.visibleRows.count == 2 && [picker selectedPlugin] == picker.rows[0] && insert.enabled,
                  "partial lowercase query finds AU and VST3 and excludes instruments and VST2");
            [picker control:picker.search textView:[NSTextView new] doCommandBySelector:@selector(moveDown:)];
            check([picker selectedPlugin] == picker.rows[1], "down arrow selects the other format");
            picker.search.stringValue = @"VST3  CLE";
            [picker filterPlugins:nil];
            check(picker.visibleRows.count == 1 && [picker selectedPlugin] == picker.rows[1],
                  "format and partial name resolve to the selected VST3 record");
            picker.search.stringValue = @"unmatched-insert";
            [picker filterPlugins:nil];
            check(![picker selectedPlugin] && !insert.enabled, "no matches disables insert and clears selection");
            self.installedPlugins = systemPlugins;
            NSDictionary *actual = nil;
            for (NSDictionary *p in systemPlugins)
                if ([p[@"format"] isEqual:@"VST3"] && [[p[@"path"] lastPathComponent] isEqual:@"Clear.vst3"])
                    actual = p;
            if (!actual) {
                for (NSDictionary *p in systemPlugins)
                    if ([p[@"identifier"] isEqual:@"aufx/lmtr/appl"]) actual = p;
            }
            check(actual != nil, "discovered a real insertable effect for the UI path");
            [self showParallel];
            for (int bus : {1, 3}) {
                NSButton *add = bus == 3 ? self.branchMasterAdd : ((SKBranchTrack *)self.branchTracks[bus]).add;
                __block BOOL typed = NO;
                NSTimer *choose = [NSTimer timerWithTimeInterval:.15 repeats:NO block:^(NSTimer *t) {
                    SKPluginBrowser *pane = self.pluginInsertBrowser;
                    NSTextView *input = (NSTextView *)pane.window.firstResponder;
                    if (input && input == pane.search.currentEditor) {
                        NSString *query = [actual[@"format"] isEqual:@"VST3"] ? @"clear" : @"lmtr";
                        [input insertText:query replacementRange:NSMakeRange(NSNotFound, 0)];
                        NSUInteger index = [pane.visibleRows indexOfObject:actual];
                        if (index != NSNotFound) {
                            [pane.table selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
                            typed = [pane selectedPlugin] == actual && pane.insertButton.enabled;
                        }
                    }
                    if (!typed) [self.branchPopover close];
                    else if (bus == 1) [input doCommandBySelector:@selector(insertNewline:)];
                    else [pane.table sendAction:pane.table.doubleAction to:pane.table.target];
                }];
                [NSRunLoop.currentRunLoop addTimer:choose forMode:NSRunLoopCommonModes];
                [add performClick:nil];
                pump(.4);
                check(typed, "typing in the focused insert dialog shows the real matching effect");
                NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:20];
                while (self.branchBusy && deadline.timeIntervalSinceNow > 0) pump(.02);
                const auto &chain = branchGraph.inserts(bus);
                check(!self.branchBusy && chain.size() == 1 && chain[0].format == str(actual[@"format"]) &&
                      !chain[0].parameters.empty(), bus == 3 ? "double-click loads the selected effect on Master" :
                                                                "Return loads the selected effect on track B");
                std::cout << "Loaded " << chain[0].name << " (" << chain[0].format << "), parameters="
                          << chain[0].parameters.size() << std::endl;
            }
            [self cancelParallel:nil];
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
