@implementation SKApp (GainControlChecks)
- (void)runGainControlChecks {
    int checks = 0;
    auto check = [&](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++checks << " " << name << std::endl;
    };
    auto snapshot = [&](NSString *name) {
        [self.root layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
        [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:rep];
        return [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
            writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                            stringByAppendingPathComponent:name]
             atomically:YES];
    };
    try {
        check(self.renderPath != nil, "isolated settings");
        [self stop];
        self.muted = YES;
        BranchGraph graph;
        graph.tracks[0].faderDB = -6;
        graph.tracks[0].gain.points = {{0, -12}, {100, 6}};
        HostedEffect fx;
        fx.format = "AU";
        fx.identifier = "test";
        fx.name = "state fixture";
        fx.state = "YWJj";
        fx.controllerState = "ZGVm";
        fx.bypass = true;
        EffectParameter param;
        param.curve.value = .25;
        param.curve.points = {{0, .1}, {100, .9}};
        fx.parameters = {param};
        graph.tracks[1].effects = {fx, fx};
        graph.tracks[1].effects[1].identifier = "second";
        auto preset = branchPresetJSON(graph, 101, 48000);
        NSData *encoded = [NSJSONSerialization dataWithJSONObject:preset options:0 error:nil];
        NSString *json = [[NSString alloc] initWithData:encoded encoding:NSUTF8StringEncoding];
        check(![json containsString:@"points"] && ![json containsString:@"curve"] &&
                  ![json containsString:@"frames"] && ![json containsString:@"rate"],
              "preset contains no automation or timeline metadata");
        auto recalled = branchPresetFromJSON(preset, 10000);
        check(recalled.tracks[0].faderDB == -6 && recalled.tracks[0].gain.points.empty() &&
                  recalled.tracks[0].gain.value == 0 && recalled.tracks[1].mute,
              "preset recalls static fader and mute only");
        auto &restored = recalled.tracks[1].effects;
        check(restored.size() == 2 && restored[1].identifier == "second" && restored[0].bypass &&
                  restored[0].state == fx.state &&
                  restored[0].controllerState == fx.controllerState &&
                  restored[0].parameters[0].curve.value == .25 &&
                  restored[0].parameters[0].curve.points.empty(),
              "preset retains insert order bypass private state and static parameters");
        auto loaded = applyBranchPreset(recalled, graph);
        check(loaded.tracks[0].gain.points.size() == 2 &&
                  loaded.tracks[1].effects[0].parameters[0].curve.points.size() == 2,
              "loading preserves current song curves without scaling");
        graph.tracks[0].gain.value = -3;
        auto legacy = branchPresetFromJSON(@{
            @"format" : @"shengke.branch-preset",
            @"version" : @1,
            @"frames" : @101,
            @"graph" : @{@"version": @4, @"tracks": graphJSON(graph)[@"tracks"]}
        },
                                           9999);
        check(legacy.tracks[0].faderDB == -3 && legacy.tracks[0].gain.points.empty() &&
                  legacy.tracks[1].effects[0].parameters[0].curve.points.empty(),
              "legacy preset discards stored automation");

        BranchStems stems;
        for (auto &s : stems)
            s.assign(4096 * 2, .5f);
        graph = {};
        graph.tracks[0].faderDB = -6;
        graph.tracks[0].gain.value = -6;
        BranchMixer mixer;
        mixer.configure(graph, 48000, true);
        std::array<float, 3> peaks{};
        auto output = mixer.mix(stems, 2, 0, 512, &peaks);
        double expected = .5 * std::pow(10., -12. / 20);
        check(std::abs(output[0] - expected) < 1e-7 && std::abs(peaks[0] - expected) < 1e-7 &&
                  peaks[1] == 0 && peaks[2] == 0,
              "meter uses post-fader post-curve audible track signal");
        graph.tracks[0].mute = true;
        mixer.configure(graph, 48000);
        mixer.mix(stems, 2, 512, 512, &peaks);
        mixer.mix(stems, 2, 1024, 512, &peaks);
        check(peaks[0] == 0, "muted track meter reaches silence after ramp");
        graph.tracks[0].mute = false;
        graph.tracks[1].mute = false;
        graph.tracks[1].solo = true;
        mixer.configure(graph, 48000, true);
        mixer.mix(stems, 2, 0, 512, &peaks);
        check(peaks[0] == 0 && peaks[1] == .5 && peaks[2] == 0, "meters respect Solo and Mute");

        auto fixtureSource = Document::from(48000, 2, std::vector<float>(96000 * 2, .8f));
        fixtureSource.keys.regions.push_back({{0, 96000}, {0, false}, 1, true, 1});
        fixtureSource.markers.push_back({1234, "keep"});
        editor.load(fixtureSource);
        AutomationCurve curve;
        curve.points = {{0, 0}, {24000, -12}, {48000, 6}, {95999, 0}};
        editor.setVolumeCurve(curve);
        auto first = editor.state.audio;
        auto values = first.samples({0, first.frames()});
        check(values.size() == 192000 && std::abs(values[48000] - .8 * std::pow(10., -.6)) < 1e-6 &&
                  values[96000] > 1 && values[96000] == values[96001],
              "single-track curve changes audio with float headroom and linked channels");
        check(first.markers[0].frame == 1234 && first.keys.regions[0].range.end == 96000,
              "compensation preserves marker key and duration positions");
        curve.points[2].value = -6;
        editor.setVolumeCurve(curve);
        auto final = editor.state.audio;
        check(final.pieces.front().asset == first.pieces.front().asset &&
                  final.samples({0, 24000}) == first.samples({0, 24000}),
              "local node edit shares unchanged audio pieces in undo history");
        check(std::abs(final.samples({48000, 48001})[0] - .8 * std::pow(10., -.3)) < 1e-6,
              "moving existing node reapplies from source without compounding");
        editor.undo();
        check(editor.state.audio.revision == first.revision &&
                  editor.state.volume.points[2].value == 6,
              "undo restores audio and editable curve together");
        editor.redo();
        check(editor.state.audio.revision == final.revision &&
                  editor.state.volume.points[2].value == -6,
              "redo restores audio and editable curve together");
        auto metadata = editor.state.audio;
        metadata.markers.push_back({2222, "new"});
        editor.commit(metadata, editor.state.selection, "marker");
        check(editor.state.volumeBase && editor.state.volume.points.size() == 4,
              "metadata-only edit preserves compensation source");
        auto path = std::filesystem::path(str(self.renderPath)).parent_path() / "compensation.wav";
        writeAudio(final, path, Encoding::pcm(48000, 2, 32, true), nullptr, true);
        check(readAudio(path).samples({0, 96000}) == final.samples({0, 96000}),
              "saved float WAV contains exactly the compensated samples");
        auto zoomPeak = volumePeak(fixtureSource, {47990, 48010}, 0, curve);
        auto resultPeak = final.peak({47990, 48010}, 0);
        check(std::abs(zoomPeak.high - resultPeak.high) < 1e-6,
              "zoomed waveform matches compensated samples");
        editor.select({1000, 2000});
        editor.apply(Effect::Silence);
        check(!editor.state.volumeBase && editor.state.volume.points.empty() &&
                  editor.state.audio.samples({48000, 48001}) == final.samples({48000, 48001}),
              "subsequent audio edit bakes curve once without altering unrelated audio");
        editor.undo();
        check(editor.state.volumeBase && editor.state.volume.points.size() == 4,
              "undo audio edit restores editable curve");

        editor.load(demo());
        [self refresh];
        [self.root layoutSubtreeIfNeeded];
        SKWave *wave = self.root.wave;
        auto event = [&](NSEventType type, double x, double y, NSInteger clicks, NSView *view = nil) {
            return [NSEvent mouseEventWithType:type
                                      location:[(view ?: wave) convertPoint:NSMakePoint(x, y) toView:nil]
                                 modifierFlags:0
                                     timestamp:0
                                  windowNumber:self.window.windowNumber
                                       context:nil
                                   eventNumber:1
                                    clickCount:clicks
                                      pressure:1];
        };
        auto original = editor.state.audio;
        double x = [wave xAt:48000], y = [wave volumeY:0 lane:0];
        double laneHeight = (wave.bounds.size.height - 42) / editor.state.audio.channels;
        check(std::abs(y - (34 + laneHeight / 2)) < 1e-9, "single-track zero line centered");
        for (int lane = 0; lane < editor.state.audio.channels; ++lane) {
            double bottom = 34 + (lane+1)*laneHeight - 4, travel = laneHeight - 8;
            check([wave volumeValue:bottom lane:lane] == branchSilenceDB &&
                  std::abs([wave volumeValue:bottom-.25*travel lane:lane] + 8.314) < .01 &&
                  std::abs([wave volumeValue:bottom-.75*travel lane:lane] - 6) < 1e-9 &&
                  [wave volumeValue:bottom-travel-10 lane:lane] == branchFaderMaxDB,
                  "both stereo lanes use the physical fader scale and clamp at +12");
        }
        AutomationCurve legacyBoost;
        legacyBoost.points = {{48000, 16}};
        editor.setVolumeCurve(legacyBoost);
        [self refresh];
        double top = [wave volumeY:12 lane:0];
        [wave mouseDown:event(NSEventTypeLeftMouseDown, x, top+2, 1)];
        [wave mouseDragged:event(NSEventTypeLeftMouseDragged, x+15, top+2, 1)];
        [wave mouseUp:event(NSEventTypeLeftMouseUp, x+15, top+2, 1)];
        while (self.volumeCommitPending)
            [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
        check(editor.state.volume.points.size() == 1 && editor.state.volume.points[0].value == 16 &&
              editor.state.volume.points[0].frame > 48000, "horizontal drag preserves legacy gain");
        editor.load(original);
        [self refresh];
        [wave mouseDown:event(NSEventTypeLeftMouseDown, x, y, 2)];
        [wave mouseDragged:event(NSEventTypeLeftMouseDragged, x, [wave volumeY:-6 lane:0], 1)];
        check(editor.state.audio.revision == original.revision,
              "gesture preview does not commit intermediate edits");
        [wave mouseUp:event(NSEventTypeLeftMouseUp, x, y, 1)];
        while (self.volumeCommitPending)
            [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
        check(editor.state.volume.points.size() == 1 &&
                  std::abs(editor.state.volume.points[0].value + 6) < 1e-8,
              "native node gesture commits compensation");
        [self command:@20];
        check(editor.state.audio.revision == original.revision,
              "single undo reverses complete mouse gesture");
        [self command:@21];
        curve = {};
        curve.points = {
            {0, 0}, {48000, -12}, {144000, 0}, {300000, -6}, {original.frames() - 1, 0}};
        editor.setVolumeCurve(curve);
        [self refresh];
        check(snapshot(@"single-compensation.png"), "single-track compensation screenshot");

        [self showParallel];
        [self.root layoutSubtreeIfNeeded];
        for (SKBranchTrack *row in self.branchTracks) {
            check(std::abs(row.meter.frame.size.width * self.window.backingScaleFactor - 2) < 1e-8,
                  "track meter is exactly two device pixels wide");
        }
        SKBranchTrack *a = (SKBranchTrack *)self.branchTracks[0];
        branchGraph.tracks[0].gain.points = {{0, 0}, {48000, -9}, {144000, 0}};
        a.fader.doubleValue = faderPosition(-6);
        [a controlChanged:a.fader];
        check(std::abs(branchGraph.tracks[0].faderDB + 6) < 1e-8 &&
                  branchGraph.tracks[0].gain.points[1].value == -9,
              "fader never writes or replaces compensation nodes");
        [self parallelAudition:nil];
        for (int i = 0; i < 5000 && self.branchBusy; ++i) {
            NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
            if (e)
                [NSApp sendEvent:e];
        }
        check(!self.branchBusy && self.playing && branchLivePlayback,
              "related worker renders aligned stems");
        uint64_t token = generation;
        for (SKBranchTrack *row in self.branchTracks) {
            double height = row.canvas.bounds.size.height - 44;
            check([row.canvas valueAt:14] == branchSilenceDB &&
                  std::abs([row.canvas valueAt:18+.25*height]+8.314) < .01 &&
                  std::abs([row.canvas valueAt:18+.75*height]-6) < 1e-9 &&
                  [row.canvas valueAt:18+height+10] == branchFaderMaxDB,
                  "split track curve matches fader at silence, quarter, three quarters and top");
        }
        SKBranchCanvas *canvas = a.canvas;
        double nodeX = [canvas xAt:48000];
        double nodeY = [canvas yAt:-9];
        double boostY = 18 + .75 * (canvas.bounds.size.height - 44);
        [canvas mouseDown:event(NSEventTypeLeftMouseDown, nodeX, nodeY, 1, canvas)];
        [canvas mouseDragged:event(NSEventTypeLeftMouseDragged, nodeX, boostY, 1, canvas)];
        [canvas mouseUp:event(NSEventTypeLeftMouseUp, nodeX, boostY, 1, canvas)];
        check(self.playing && generation == token &&
              std::abs(branchGraph.tracks[0].gain.points[1].value - 6) < 1e-8 &&
              std::abs(self.branchPointValue.doubleValue - 6) < .001 && a.fader.doubleValue == faderPosition(-6),
              "audition continues while dragging a gain node; readout follows and static fader stays put");
        self.branchPointValue.stringValue = @"13";
        [self branchPointChanged:self.branchPointValue];
        check(self.branchInputInvalid && std::abs(branchGraph.tracks[0].gain.points[1].value - 6) < 1e-8,
              "numeric entry rejects gain above +12");
        self.branchPointValue.stringValue = @"12";
        [self branchPointChanged:self.branchPointValue];
        check(branchGraph.tracks[0].gain.points[1].value == 12, "numeric entry accepts +12");
        a.mute.state = NSControlStateValueOn;
        [a controlChanged:a.mute];
        check(self.playing && generation == token, "Mute continues playback");
        a.mute.state = NSControlStateValueOff;
        [a controlChanged:a.mute];
        [self stopParallel:nil];
        auto preview = [self branchPlaybackSamples:parallelRange];
        auto reference = renderBranches(parallelSource.samples(parallelRange), parallelSource.rate,
                                        parallelSource.channels, branchGraph, {});
        check(preview == reference,
              "preview and offline render agree for separate fader and curve");
        branchMeter = {.4, 0, 0};
        self.playing = YES;
        [self refreshParallelMeters];
        check(a.meter.level == .4f, "per-track meter receives playback-synchronized peak");
        check(snapshot(@"branch-compensation.png"), "three-track meters and gain curve screenshot");
        self.playing = NO;
        [self refreshParallelMeters];
        check(a.meter.level == 0, "stopped transport clears track meters");
        [self cancelParallel:nil];
        std::cout << "GAIN CONTROL CHECKS PASSED: " << checks << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "GAIN CONTROL FAIL after " << checks << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
