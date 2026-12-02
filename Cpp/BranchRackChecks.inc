@implementation SKApp (BranchRackChecks)
- (void)runBranchRackChecks {
    auto check = [](bool ok, const char *name) {
        if (!ok) throw std::runtime_error(name);
        std::cout << "PASS " << name << std::endl;
    };
    auto wait = [&] {
        auto until = [NSDate dateWithTimeIntervalSinceNow:15];
        while (self.branchBusy && until.timeIntervalSinceNow > 0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
        if (self.branchBusy) throw std::runtime_error("branch job timed out");
    };
    try {
        if (!self.renderPath) throw std::runtime_error("checks require an isolated workspace");
        auto folder = std::filesystem::path(str(self.renderPath)).parent_path();
        std::vector<float> signal(48000 * 2);
        for (size_t n = 0; n < signal.size()/2; ++n) {
            signal[2*n] = 1.65f * std::sin(n*.153);
            signal[2*n+1] = signal[2*n] * .7f;
        }
        Document doc = Document::from(48000, 2, signal);
        Range whole{0,doc.frames()}, range{3000,44000};
        HostedEffect fx;
        fx.format = "AU"; fx.identifier = "aufx/lmtr/appl"; fx.name = "Apple Peak Limiter";
        auto encoding = Encoding::pcm(48000, 2, 32, true);
        NSArray *args = NSProcessInfo.processInfo.arguments;
        editor.load(doc);
        [self select:range];
        bool cancelCopy = [args containsObject:@"--quit-copy-cancel"];
        if (cancelCopy || [args containsObject:@"--quit-clean"] || [args containsObject:@"--quit-discard"] || [args containsObject:@"--quit-save"]) {
            // Keep the isolated stream parked at its read-ahead limit until quitting.
            auto pieces = doc.pieces;
            for (int i=0; i<3; ++i) doc.pieces.insert(doc.pieces.end(), pieces.begin(), pieces.end());
            editor.load(doc);
            range = {3000, doc.frames()-4000};
            [self select:range];
            bool dirty = ![args containsObject:@"--quit-clean"];
            writeAudio(doc, folder/"source.wav", encoding, nullptr, true);
            if (cancelCopy) source.reset(); else source.emplace(folder/"source.wav");
            Document main = dirty ? gain(doc, range, -8) : doc;
            if (dirty) editor.commit(main, range, "main waveform edit");
            auto diskExpected = [args containsObject:@"--quit-save"] ? main : doc;
            writeAudio(diskExpected, folder/"expected.wav", encoding, nullptr, true);
            [self showParallel];
            branchGraph.tracks[0].effects = {fx};
            branchGraph.tracks[0].faderDB = -18;
            [self branchEffectsChanged];
            auto privateDir = std::filesystem::path(str(NSTemporaryDirectory()));
            std::string prefix = "shengke-plugin-" + std::to_string(NSProcessInfo.processInfo.processIdentifier) + "-";
            NSString *cachePrefix = ns((privateDir/prefix).string() + "\n");
            check([cachePrefix writeToFile:ns((folder/"cache-prefix.txt").string()) atomically:YES
                encoding:NSUTF8StringEncoding error:nil], "record this instance's private plugin directory prefix");
            auto hasWorker = [&] {
                for (const auto &entry : std::filesystem::directory_iterator(privateDir))
                    if (entry.path().filename().string().rfind(prefix, 0) == 0) return true;
                return false;
            };
            NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:3];
            while (!hasWorker() && deadline.timeIntervalSinceNow > 0)
                [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
            check(hasWorker(), "private plugin job exists before quit");
            auto cmdQ = [&] {
                NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                    modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:self.window.windowNumber
                    context:nil characters:@"q" charactersIgnoringModifiers:@"q" isARepeat:NO keyCode:12];
                if (![NSApp.mainMenu performKeyEquivalent:e]) throw std::runtime_error("quit shortcut not routed");
            };
            auto choose = [](NSModalResponse response) {
                NSTimer *timer = [NSTimer timerWithTimeInterval:.1 repeats:YES block:^(NSTimer *t) {
                    if (NSApp.modalWindow) {
                        [t invalidate];
                        [NSApp stopModalWithCode:response];
                    }
                }];
                [NSRunLoop.currentRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
            };
            if (dirty) {
                choose(NSAlertSecondButtonReturn);
                cmdQ();
                check(self.branchWorkspace && editor.dirty() && branchGraph.tracks[0].faderDB == -18 &&
                          branchGraph.tracks[0].effects.size() == 1, "cancel quit keeps main edits and branch draft");
                if (cancelCopy) {
                    choose(NSAlertFirstButtonReturn);
                    cmdQ();
                    check(self.savePanel && self.branchWorkspace, "quit from unsaved audio offers Save a Copy");
                    [self.savePanel cancel:nil];
                    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:4];
                    while (self.savePanel && limit.timeIntervalSinceNow > 0)
                        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
                    check(!self.savePanel && self.panelOpen && self.branchWorkspace && editor.dirty() &&
                          branchGraph.tracks[0].faderDB == -18, "cancelling the save sheet keeps the branch draft");
                }
                choose([args containsObject:@"--quit-save"] ? NSAlertFirstButtonReturn : NSAlertThirdButtonReturn);
            }
            [self applyBranchMix]; // exercise quit with a render in flight
            std::cout << "QUIT FIXTURE READY" << std::endl;
            cmdQ();
            return;
        }
        [self showParallel];
        [self.root layoutSubtreeIfNeeded];
        for (SKBranchTrack *row in self.branchTracks)
            check(row.add.enabled && !row.bake.enabled && NSMaxY(row.bake.frame) <= NSMinY(row.automation.frame),
                  "track has its own print button below automation");
        check(self.branchMasterRack.superview == self.root && self.branchMasterAdd.tag == 3 &&
              NSMaxY(self.branchMasterRack.frame) == NSMinY(self.root.loudnessView.frame),
              "Master insert rack immediately above loudness meter");
        int t = 0;
        SKBranchTrack *a = (SKBranchTrack *)self.branchTracks[t];
        auto &track = branchGraph.tracks[t];
        track.mute = true; track.solo = true; track.faderDB = -4;
        track.gain.points = {{0,-2},{range.size()-1,-3}};
        track.effects = {fx}; branchGraph.master = {fx};
        [self branchEffectsChanged];
        auto clickBake = [&] {
            if (![NSApp sendAction:a.bake.action to:a.bake.target from:a.bake]) throw std::runtime_error("print action");
        };
        auto render = [&](const std::vector<float> &input, const BranchGraph &graph) {
            return pluginJob(@{@"operation":@"render", @"frames":@(input.size()/2), @"rate":@48000,
                @"channels":@2, @"graph":graphJSON(graph)}, input).audio;
        };
        BranchGraph one; one.tracks[0].effects = {fx};
        auto dry = doc.samples(range);
        auto first = render(dry, one);
        check(first != dry && a.bake.enabled, "real system limiter produces a changed signal");
        clickBake(); wait();
        check(branchBases[0] && branchBases[0]->samples(range) == first && track.effects.empty() && !a.bake.enabled,
              "print writes only the inserts and clears the chain on success");
        check(track.mute && track.solo && track.faderDB == -4 && track.gain.points.size() == 2 &&
                  branchGraph.master.size() == 1 && !branchBases[1] && !branchBases[2] &&
                  branchBases[0]->samples({0,range.begin}) == doc.samples({0,range.begin}) &&
                  editor.state.audio.revision == doc.revision && !editor.dirty(),
              "printing muted track preserves automation, fader, other tracks, master, source and selection edges");
        auto bad = fx; bad.identifier = "aufx/xxxx/xxxx";
        track.effects = {bad}; [a refresh]; clickBake(); wait();
        check(track.effects.size() == 1 && branchBases[0]->samples(range) == first, "failed print retains inserts and audio");
        track.effects = {fx}; [a refresh]; clickBake(); [self stopParallel:nil];
        check(track.effects.size() == 1 && branchBases[0]->samples(range) == first, "cancelled print leaves draft intact");
        auto second = render(first, one);
        clickBake(); wait();
        check(branchBases[0]->samples(range) == second && track.effects.empty(), "subsequent print processes the printed waveform");
        track.solo = false; track.mute = false; track.faderDB = 0; track.gain = {};
        branchGraph.tracks[1].mute = false;
        HostedEffect bypassed = fx; bypassed.bypass = true;
        branchGraph.master = {bypassed, fx};
        [self branchEffectsChanged];
        NSMenu *masterMenu = self.branchMasterMenu.menu;
        [[masterMenu itemAtIndex:1].submenu update];
        check([[masterMenu itemAtIndex:1].submenu itemWithTitle:@"编辑…"].enabled &&
              [[masterMenu itemAtIndex:1].submenu itemWithTitle:@"下移"].enabled,
              "Master slot actions available through native menu validation");
        auto preset = branchPresetJSON(branchGraph, range.size(), doc.rate);
        auto restored = branchPresetFromJSON(preset, range.size());
        check(restored.master.size() == 2 && restored.master[0].bypass && !restored.master[1].bypass,
              "master insert order and bypass survive preset recall");
        NSMutableDictionary *old = [preset mutableCopy]; old[@"version"] = @2;
        NSMutableDictionary *oldGraph = [old[@"graph"] mutableCopy]; oldGraph[@"version"] = @4;
        [oldGraph removeObjectForKey:@"master"]; old[@"graph"] = oldGraph;
        check(branchPresetFromJSON(old, range.size()).master.empty(), "old preset loads with an empty master");
        auto sum = second;
        for (size_t i=0; i<sum.size(); ++i) sum[i] += dry[i];
        auto expectedWet = render(sum, one);
        auto preview = [self branchPlaybackSamples:range];
        Range located{range.begin + 28000, range.begin + 30000};
        auto mid = [self branchPlaybackSamples:located];
        Frame local = located.begin - range.begin;
        Frame warm = PreviewTrack::warmStart(local, doc.rate);
        std::vector<float> seekInput(sum.begin() + warm * doc.channels, sum.end());
        auto seekReference = render(seekInput, one);
        check(std::equal(mid.begin(), mid.end(), seekReference.begin() + (local-warm) * doc.channels,
                         [](float a, float b){return std::abs(a-b) < 1e-5f;}),
              "locating with a master limiter warms and aligns the summed input");
        [self applyBranchMix]; wait();
        auto applied = editor.state.audio.samples(range);
        double error=0, previewError=0;
        for (size_t i=0; i<applied.size(); ++i) {
            if (i>=1440 && i+1440<applied.size()) error=std::max(error,std::abs(double(applied[i])-expectedWet[i]));
            previewError=std::max(previewError,std::abs(double(applied[i])-preview.at(i)));
        }
        check(!self.branchWorkspace && preview.size()==applied.size() && error < 1e-5 && previewError < 1e-5,
              "master processes summed dry and printed branches once; preview equals final output including edges");
        check(editor.state.audio.samples({0,range.begin}) == doc.samples({0,range.begin}) &&
              editor.state.audio.samples({range.end,whole.end}) == doc.samples({range.end,whole.end}),
              "outside selection stays sample-identical");
        editor.undo(); check(editor.state.audio.samples(whole)==signal && !editor.canUndo(), "one undo restores main audio");
        editor.redo(); check(editor.state.audio.samples(range)==applied, "one redo restores processed mix");
        writeAudio(editor.state.audio, folder/"mix.wav", encoding, nullptr, true);
        check(readAudio(folder/"mix.wav").samples(range)==applied, "float WAV rereads with printed and master effects");
        std::cout << "BRANCH RACK CHECKS PASSED" << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "BRANCH RACK FAIL: " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
