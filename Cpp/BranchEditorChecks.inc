// Drive the installed Clear window through macOS accessibility; use only an isolated document.
@implementation SKApp (BranchEditorChecks)
- (void)runBranchEditorChecks {
    auto check = [](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << name << std::endl;
    };
    auto pump = [](double seconds) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (end.timeIntervalSinceNow > 0) {
            NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
            if (e)
                [NSApp sendEvent:e];
        }
    };
    auto wait = [&](auto done, double seconds = 12.) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (!done() && end.timeIntervalSinceNow > 0)
            pump(.025);
        return bool(done());
    };
    try {
        if (!self.renderPath)
            throw std::runtime_error("isolated notes required");
        auto folder = std::filesystem::path(str(self.renderPath)).parent_path();
        std::vector<float> samples(2 * 48000);
        for (int f = 0; f < 48000; ++f)
            samples[f * 2] = samples[f * 2 + 1] =
                .25f * std::sin(f * 2 * M_PI * 310. / 48000) + .14f * std::sin(f * 2 * M_PI * 760. / 48000);
        auto song = Document::from(48000, 2, samples);
        auto pieces = song.pieces;
        for (int i = 0; i < 59; ++i)
            song.pieces.insert(song.pieces.end(), pieces.begin(), pieces.end());
        editor.load(song);
        [self showParallel];
        HostedEffect clear;
        clear.format = "VST3";
        clear.path = "/Library/Audio/Plug-Ins/VST3/Clear.vst3";
        clear.name = "Clear";
        [self probeBranchEffect:clear track:0];
        check(wait([&] { return !self.branchBusy; }) && branchGraph.tracks[0].effects.size() == 1,
              "installed Clear VST3 inserted");
        SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[0];
        [row.edit performClick:nil];
        check(branchEditors.size() == 1 && !self.branchBusy && row.fader.enabled && row.bypass.enabled,
              "editor opens without locking the timeline, fader or bypass");
        auto link = branchEditors.begin()->second.link;
        check(wait([&] { return link->commands().editorPID.load() > 0; }), "vendor window ready");
        [row.edit performClick:nil];
        check(branchEditors.size() == 1, "reopening the same slot reuses the existing editor");
        self.muted = NO;
        self.volume = 1;
        self.engine.mainMixerNode.outputVolume = 0;
        [self parallelAudition:nil];
        auto level = std::make_shared<std::atomic<double>>(0.);
        [self.player installTapOnBus:0
                          bufferSize:512
                              format:nil
                               block:^(AVAudioPCMBuffer *b, AVAudioTime *) {
                                   if (!b.frameLength)
                                       return;
                                   double sq = 0;
                                   for (unsigned f = 0; f < b.frameLength; ++f)
                                       sq += std::pow(b.floatChannelData[0][f], 2);
                                   level->store(std::sqrt(sq / b.frameLength));
                               }];
        check(wait([&] {
                  return self.playing && level->load() > .03 && link->commands().nextBlock.load() > 60;
              }),
              "playing actual processed sound and sending audio to vendor meters");
        auto token = generation;
        pump(.6);
        auto baseline = level->load();
        // Wait for the external accessibility driver while continuing the AppKit event loop.
        NSString *pid = [NSString stringWithFormat:@"%d", link->commands().editorPID.load()];
        [pid writeToFile:ns((folder / "editor-pid").string())
              atomically:YES
                encoding:NSUTF8StringEncoding
                   error:nil];
        check(wait([&] { return std::filesystem::exists(folder / "gesture-done"); }, 65),
              "real vendor control gesture completed");
        bool changed =
            wait([&] { return link->commands().revision.load() >= 2 && level->load() < baseline * .55; }, 4);
        std::cout << "LIVE SIGNAL before=" << baseline << " now=" << level->load()
                  << " rev=" << link->commands().revision.load() << " playing=" << self.playing
                  << " parameter=" << branchGraph.tracks[0].effects[0].parameters[0].curve.value
                  << " status=" << str(self.parallelStatus.stringValue) << std::endl;
        check(changed, "vendor knob changes audible player output before closing");
        check(self.playing && token == generation, "knob changes preserve transport generation");
        std::cout << "RMS before=" << baseline << " after=" << level->load()
                  << " revision=" << link->commands().revision.load() << std::endl;
        row.bypass.state = NSControlStateValueOn;
        [row controlChanged:row.bypass];
        check(wait([&] { return level->load() > .13; }) && generation == token,
              "bypass compares original sound in place");
        row.bypass.state = NSControlStateValueOff;
        [row controlChanged:row.bypass];
        check(wait([&] { return level->load() < baseline * .55; }),
              "return to adjusted wet signal with editor open");
        auto clickWave = [&](double fraction) {
            NSPoint local = NSMakePoint(8 + (row.canvas.bounds.size.width - 16) * fraction, 8);
            NSPoint point = [row.canvas convertPoint:local toView:nil];
            NSEvent *click = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                                location:point
                                           modifierFlags:0
                                               timestamp:0
                                            windowNumber:self.window.windowNumber
                                                 context:nil
                                             eventNumber:1
                                              clickCount:1
                                                pressure:1];
            [row.canvas mouseDown:click];
            [row.canvas mouseUp:click];
        };
        clickWave(.5);
        std::cout << "SEEK playing=" << self.playing << " frame=" << self.playhead
                  << " expected=" << song.frames() / 2
                  << " focus=" << (self.window.firstResponder == row.canvas) << std::endl;
        check(self.playing && self.playhead >= song.frames() * .49 &&
                  self.window.firstResponder == row.canvas && branchEditors.size() == 1,
              "click the waveform while playing to locate and keep listening");
        [self branchTransport:35];
        clickWave(.25);
        auto pausedAt = self.playhead;
        pump(.2);
        check(self.paused && !self.playing && pausedAt == self.playhead, "paused locate stays paused");
        [self branchTransport:35];
        check(wait([&] { return self.playing && self.playhead > pausedAt; }), "resume at new cursor");
        auto editorKey = [&](CGKeyCode code) {
            for (bool down : {true, false}) {
                CGEventRef event = CGEventCreateKeyboardEvent(nullptr, code, down);
                CGEventPostToPid(link->commands().editorPID.load(), event);
                CFRelease(event);
            }
        };
        editorKey(43);
        check(wait([&] { return self.paused; }, 3), "comma in the native editor pauses audition");
        editorKey(43);
        check(wait([&] { return self.playing; }, 3), "comma in the native editor resumes audition");
        editorKey(49);
        check(wait([&] { return !self.playing && !self.paused; }, 3),
              "space in the native editor stops audition");
        check(branchEditors.size() == 1 && !link->cancelled.load(), "stopping audition keeps plugin editor");
        NSURL *url = [NSURL fileURLWithPath:ns((folder / "live.skbranch").string())];
        [self writeBranchPreset:url];
        check(wait([&] { return std::filesystem::exists(folder / "live.skbranch"); }) &&
                  branchEditors.size() == 1,
              "save exact full plugin state with editor still open");
        NSDictionary *preset = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfURL:url]
                                                               options:0
                                                                 error:nil];
        auto saved = branchPresetFromJSON(preset, song.frames()).tracks[0].effects[0];
        check(!saved.state.empty() && saved.editorLink.empty() &&
                  saved.parameters[0].curve.value ==
                      branchGraph.tracks[0].effects[0].parameters[0].curve.value,
              "preset contains changed parameter and opaque vendor state without session identity");
        [self.player removeTapOnBus:0];
        HostedEffect limiter;
        limiter.format = "AU";
        limiter.identifier = "aufx/lmtr/appl";
        limiter.name = "Apple Peak Limiter";
        [self probeBranchEffect:limiter track:3];
        check(wait([&] { return !self.branchBusy; }) && branchGraph.master.size() == 1,
              "real AU inserted on Master");
        [self branchEdit:self.branchMasterAdd];
        auto masterLink = branchEditors.at(branchGraph.master[0].editorLink).link;
        check(wait([&] { return masterLink->commands().editorPID.load() > 0; }) && branchEditors.size() == 2,
              "Master AU and track Clear editors can coexist");
        [self branchRemove:self.branchMasterAdd];
        check(branchEditors.size() == 1 && !std::filesystem::exists(masterLink->path) &&
                  !link->cancelled.load(),
              "removing Master insert discards only its editor");
        [self parallelApplyAction:nil];
        check(wait([&] { return !self.branchWorkspace; }, 50) && editor.canUndo(),
              "apply the audible Clear settings directly from an open editor");
        auto printed = editor.state.audio.samples({48000, 96000});
        double squared = 0;
        for (float sample : printed)
            squared += double(sample) * sample;
        double rms = std::sqrt(squared / printed.size());
        check(rms > baseline * .37 && rms < baseline * .43 && editor.state.audio.frames() == song.frames(),
              "applied audio matches minus eight dB and keeps length");
        editor.undo();
        check(editor.state.audio.revision == song.revision && !editor.canUndo(),
              "one undo restores original audio");
        check(branchEditors.empty() && !std::filesystem::exists(link->path),
              "committed session releases isolated editor cache");
        [self showParallel];
        [self probeBranchEffect:clear track:0];
        check(wait([&] { return !self.branchBusy; }) && branchGraph.tracks[0].effects.size() == 1,
              "new draft opens independently");
        [self branchEdit:((SKBranchTrack *)self.branchTracks[0]).edit];
        auto discardLink = branchEditors.begin()->second.link;
        [self cancelParallel:nil];
        check(branchEditors.empty() && !std::filesystem::exists(discardLink->path) &&
                  editor.state.audio.revision == song.revision,
              "discard while opening cleans up and leaves source intact");
        std::cout << "LIVE EDITOR CHECKS PASSED" << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "LIVE EDITOR FAIL: " << e.what() << std::endl;
        [self cancelParallel:nil];
        finishPluginJobs();
        std::exit(1);
    }
}
- (void)runBranchFeedbackChecks {
    auto check = [](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << name << std::endl;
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
    auto wait = [&](auto done, double seconds = 25.) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (!done() && end.timeIntervalSinceNow > 0)
            pump(.03);
        return bool(done());
    };
    auto mouse = [&](NSView *view, NSPoint at, NSEventType type) {
        return [NSEvent mouseEventWithType:type
                                  location:[view convertPoint:at toView:nil]
                             modifierFlags:0
                                 timestamp:0
                              windowNumber:view.window.windowNumber
                                   context:nil
                               eventNumber:1
                                clickCount:1
                                  pressure:1];
    };
    try {
        if (!self.renderPath)
            throw std::runtime_error("isolated fixture required");
        editor.load(Document{});
        [self refresh];
        self.root.wave.anchor = 9900;
        auto emptyClick = mouse(self.root.wave, NSMakePoint(290, 90), NSEventTypeLeftMouseDown);
        [self.root.wave mouseDown:emptyClick];
        [self.root.wave mouseDragged:emptyClick];
        [self.root.wave mouseUp:emptyClick];
        [self.root.wave rightMouseDown:emptyClick];
        [self.root.wave scrollWheel:emptyClick];
        check(!self.window.attachedSheet && !editor.canUndo() && !self.playing,
              "blank waveform ignores clicks and stale drag anchor");
        std::vector<float> period(96000);
        for (int f = 0; f < 48000; ++f)
            period[f * 2] = period[f * 2 + 1] = .16 * std::sin(f * .084);
        auto song = Document::from(48000, 2, std::move(period));
        auto initial = song.pieces;
        NSString *fixture = NSProcessInfo.processInfo.environment[@"SK_CHECK_BRANCH_PRESET"];
        for (int n = 1; n < (fixture ? 444 : 5); ++n)
            song.pieces.insert(song.pieces.end(), initial.begin(), initial.end());
        editor.load(song);
        [self showParallel];
        auto row = (SKBranchTrack *)self.branchTracks[1];
        [row.solo performClick:nil];
        check(branchGraph.tracks[1].solo && !branchGraph.tracks[1].mute && branchAudible(branchGraph, 1) &&
                  !branchAudible(branchGraph, 0),
              "solo immediately unmutes and isolates B");
        auto recall =
            branchPresetFromJSON(branchPresetJSON(branchGraph, song.frames(), song.rate), song.frames());
        recall.tracks[1].setSolo(false);
        [row.solo performClick:nil];
        check(branchGraph.tracks[1].mute && !branchGraph.tracks[1].solo && recall.tracks[1].mute,
              "leaving temporary solo restores the earlier mute, including preset recall");
        [row.solo performClick:nil];
        [row.mute performClick:nil];
        check(!branchGraph.tracks[1].solo && branchGraph.tracks[1].mute && branchAudible(branchGraph, 0),
              "muting a soloed bus restores the other routes");
        [self branchInsert:self.branchMasterAdd];
        check(self.branchPopover.shown && !NSApp.modalWindow, "insertion picker is nonmodal");
        auto outside = mouse(row.canvas, NSMakePoint(35, 12), NSEventTypeLeftMouseDown);
        [NSApp postEvent:outside atStart:YES];
        [NSApp postEvent:mouse(row.canvas, NSMakePoint(35, 12), NSEventTypeLeftMouseUp) atStart:NO];
        check(wait([&] { return !self.branchPopover.shown && self.branchSelectedTrack == 1; }, 3),
              "one outside click dismisses picker and operates the timeline");
        [self branchInsert:self.branchMasterAdd];
        auto picker = self.pluginInsertBrowser;
        check(wait([&] { return picker.rows.count > 0; }), "installed inventory ready");
        picker.search.stringValue = @"l2";
        [picker filterPlugins:nil];
        NSInteger index = -1;
        for (NSDictionary *r in picker.visibleRows)
            if ([r[@"format"] isEqual:@"AU"] &&
                [r[@"name"] localizedCaseInsensitiveContainsString:@"Pro-L 2"]) {
                index = [picker.visibleRows indexOfObject:r];
                break;
            }
        check(index >= 0, "compact l2 search finds installed FabFilter Pro-L 2 AU");
        [picker.table scrollRowToVisible:index];
        NSRect bounds = [picker.table rectOfRow:index];
        NSPoint scrollOrigin = picker.table.enclosingScrollView.contentView.bounds.origin;
        [picker.table
            mouseDown:mouse(picker.table, NSMakePoint(35, NSMidY(bounds)), NSEventTypeLeftMouseDown)];
        [picker filterPlugins:nil];
        check(picker.table.selectedRow == index &&
                  NSEqualPoints(scrollOrigin, picker.table.enclosingScrollView.contentView.bounds.origin),
              "mouse selection and search blur keep the same scroll position");
        [picker.insertButton performClick:nil];
        auto runningEditor = [&](const HostedEffect &fx) {
            auto it = branchEditors.find(fx.editorLink);
            return it != branchEditors.end() && it->second.link->commands().editorPID.load() > 0;
        };
        check(wait([&] { return branchGraph.master.size() == 1 && runningEditor(branchGraph.master[0]); }),
              "insert opens real Master Pro-L 2 editor on first attempt");
        auto master = branchEditors.at(branchGraph.master[0].editorLink).link;
        check(self.branchMasterEdit.enabled && self.branchMasterEdit.image && row.edit.image,
              "direct square edit glyph on Master and track");
        HostedEffect clear;
        clear.name = "Clear";
        clear.format = "VST3";
        clear.path = "/Library/Audio/Plug-Ins/VST3/Clear.vst3";
        [self probeBranchEffect:clear track:1];
        check(wait([&] {
                  return !branchGraph.tracks[1].effects.empty() &&
                         runningEditor(branchGraph.tracks[1].effects[0]);
              }),
              "new track insert automatically opens its own editor");
        auto track = branchEditors.at(branchGraph.tracks[1].effects[0].editorLink).link;
        auto shown = [&](pid_t pid, NSString *title) {
            NSArray *windows = CFBridgingRelease(
                CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
            for (NSDictionary *w in windows)
                if ([w[(id)kCGWindowOwnerPID] intValue] == pid &&
                    [w[(id)kCGWindowLayer] integerValue] == NSFloatingWindowLevel &&
                    [w[(id)kCGWindowName] isEqual:title])
                    return true;
            return false;
        };
        check(wait(
                  [&] {
                      return shown(master->commands().editorPID.load(),
                                   @"Master · 插入 1 · FabFilter: Pro-L 2") &&
                             shown(track->commands().editorPID.load(), @"B 轨 · 插入 1 · Clear");
                  },
                  4),
              "both vendor windows visible and floating with bus and slot titles");
        check(master->commands().x.load() != track->commands().x.load() ||
                  master->commands().y.load() != track->commands().y.load(),
              "editor placement exposes both windows");
        [self.window makeKeyAndOrderFront:nil];
        SKBranchWorkspace *ws = (SKBranchWorkspace *)self.branchWorkspace;
        [ws.savePreset performClick:nil];
        self.presetName.stringValue = @"现场";
        [self.presetName sendAction:self.presetName.action to:self.presetName.target];
        check(wait([&] {
                  for (NSMenuItem *it in ws.loadPreset.menu.itemArray)
                      if (it.representedObject && [it.title isEqual:@"现场"])
                          return true;
                  return false;
              }),
              "named preset saved in built-in list while editors remain open");
        auto savedItem = [ws.loadPreset.menu itemWithTitle:@"现场"];
        // The menu's first item displays the active preset; find its selectable item.
        for (NSMenuItem *it in ws.loadPreset.menu.itemArray)
            if (it.representedObject)
                savedItem = it;
        [ws.loadPreset.menu update];
        check(savedItem.enabled, "native application menu validation enables saved preset");
        [ws.loadPreset.menu performActionForItemAtIndex:[ws.loadPreset.menu indexOfItem:savedItem]];
        check(wait([&] { return !self.branchBusy; }) && branchGraph.master.size() == 1 &&
                  self.activePresetURL,
              "built-in list recalls preset");
        if (fixture) {
            [self loadBranchPresetURL:[NSURL fileURLWithPath:fixture]];
            check(wait([&] { return !self.branchBusy; }, 90) && [self.activePresetURL.path isEqual:fixture],
                  "original user preset validated read-only on isolated audio");
        }
        if (!fixture) {
            branchGraph.tracks[0].faderDB = -6;
            [self branchChanged];
        }
        [self branchEdit:self.branchMasterEdit];
        check(wait([&] { return runningEditor(branchGraph.master[0]); }),
              "one click reopens selected Master insert");
        [self parallelApplyAction:nil];
        check(self.branchApplying && self.branchWorkspace.hidden && !self.root.wave.hidden &&
                  self.branchResultBanner.superview,
              "apply immediately returns to main waveform with progress");
        check(wait([&] { return self.branchBusy && self.branchApplying && parallelProgress; }, 8),
              "offline rendering started from live editor snapshot");
        [self stopParallel:nil];
        check(!self.branchApplying && !self.branchWorkspace.hidden &&
                  editor.state.audio.revision == song.revision && runningEditor(branchGraph.master[0]),
              "cancel restores the draft and its existing editor");
        [self parallelApplyAction:nil];
        double started = NSProcessInfo.processInfo.systemUptime;
        bool finished = wait([&] { return !self.branchApplying; }, 450);
        std::cout << "APPLY " << song.seconds() << " s, wall "
                  << NSProcessInfo.processInfo.systemUptime - started << " s, status " << str(self.status)
                  << " branch=" << (self.branchWorkspace != nil) << " hidden=" << self.root.wave.hidden
                  << " undo=" << editor.canUndo() << " frames=" << editor.state.audio.frames()
                  << " sampleChange="
                  << (editor.state.audio.samples({48000, 96000}) != song.samples({48000, 96000}))
                  << std::endl;
        check(finished && !self.branchWorkspace && !self.root.wave.hidden && editor.canUndo() &&
                  editor.state.audio.frames() == song.frames() &&
                  editor.state.audio.samples({48000, 96000}) != song.samples({48000, 96000}),
              "apply completes, main waveform contains real mixed output with original length");
        editor.undo();
        check(editor.state.audio.revision == song.revision, "single undo restores the original");
        std::cout << "BRANCH FEEDBACK PASSED" << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "BRANCH FEEDBACK FAIL " << e.what() << " status=" << str(self.parallelStatus.stringValue)
                  << std::endl;
        [self cancelParallel:nil];
        finishPluginJobs();
        std::exit(1);
    }
}
@end
