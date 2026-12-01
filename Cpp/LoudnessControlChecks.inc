@implementation SKApp (LoudnessControlChecks)
- (void)runLoudnessControlChecks {
    int count = 0;
    auto check = [&](bool pass, const char *name) {
        if (!pass) throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
    };
    auto pump = [](double seconds) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (end.timeIntervalSinceNow > 0)
            [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.003]];
    };
    auto finish = [&] {
        for (int i = 0; i < 2000 && self.volumeCommitPending; ++i) pump(.003);
        if (self.volumeCommitPending) throw std::runtime_error("compensation commit timeout");
    };
    auto event = [&](NSView *view, NSPoint p, NSEventType type, NSEventModifierFlags flags = 0) {
        return [NSEvent mouseEventWithType:type location:[view convertPoint:p toView:nil]
            modifierFlags:flags timestamp:0 windowNumber:self.window.windowNumber context:nil
            eventNumber:1 clickCount:1 pressure:1];
    };
    auto snapshot = [&](NSString *name) {
        [self.root layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
        [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:rep];
        return [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
            writeToFile:[self.renderPath.stringByDeletingLastPathComponent stringByAppendingPathComponent:name]
            atomically:YES];
    };
    try {
        [self stop];
        self.muted = YES;
        self.loop = NO;
        std::vector<float> mono(48000 * 20), stereo(mono.size() * 2);
        for (size_t i = 0; i < mono.size(); ++i) {
            mono[i] = .1 * std::sin(i * 1000 * 2 * M_PI / 48000);
            stereo[i * 2] = stereo[i * 2 + 1] = mono[i];
        }
        LoudnessMeter m(48000, 1), s(48000, 2);
        m.add(mono.data(), mono.size()); s.add(stereo.data(), mono.size());
        auto mr = m.get(), sr = s.get();
        std::cout << "LUFS mono=" << mr.integrated << " stereo=" << sr.integrated << std::endl;
        check(std::abs(mr.integrated + 23) < .15 && std::abs(sr.integrated + 20) < .15,
              "1 kHz calibrated mono/stereo loudness, correct channel sum");
        check(std::abs(sr.momentary - sr.shortTerm) < .03 && std::abs(sr.momentary - sr.integrated) < .15,
              "M/S/I settle consistently on steady tone");
        LoudnessMeter chunks(48000, 2);
        for (size_t f = 0; f < mono.size(); f += 137)
            chunks.add(stereo.data() + f * 2, std::min<size_t>(137, mono.size() - f));
        check(std::abs(chunks.get().integrated - sr.integrated) < .001,
              "meter result independent of audio block boundaries");
        auto quiet = stereo;
        for (auto &v : quiet) v *= std::pow(10., -6. / 20);
        LoudnessMeter lower(48000, 2); lower.add(quiet.data(), mono.size());
        check(std::abs(lower.get().integrated - sr.integrated + 6) < .1,
              "six dB compensation causes six LU loudness change");
        std::vector<float> silence(48000 * 2 * 4);
        s.add(silence.data(), silence.size() / 2);
        check(s.get().momentary < -100 && s.get().shortTerm < -100 &&
                  std::abs(s.get().integrated - sr.integrated) < .2,
              "silence clears live windows and is gated out of integrated loudness");
        LoudnessMeter digitalSilence(48000, 2); digitalSilence.add(silence.data(), silence.size() / 2);
        check(!std::isfinite(digitalSilence.get().momentary) && !std::isfinite(digitalSilence.get().integrated),
              "digital silence has no finite loudness or integrated level");
        s.reset(4);
        check(s.get().epoch == 4 && s.get().seconds == 0 && !std::isfinite(s.get().integrated),
              "reset clears statistics and marks a new measurement epoch");
        s.add(stereo.data(), 4800);
        check(!std::isfinite(s.get().momentary) && !std::isfinite(s.get().shortTerm),
              "incomplete measurement windows do not display fabricated readings");

        auto audio = Document::from(48000, 2, stereo);
        editor.load(audio); [self refresh]; [self.root layoutSubtreeIfNeeded];
        SKWave *wave = self.root.wave;
        [self command:@30]; pump(.65);
        uint64_t token = generation;
        check(std::abs(loudnessReading.momentary + 20) < .15 && !std::isfinite(loudnessReading.shortTerm),
              "live meter follows played samples even when monitor is muted");
        NSPoint point = NSMakePoint([wave xAt:48000 * 5], [wave volumeY:0 lane:0]);
        [wave mouseDown:event(wave, point, NSEventTypeLeftMouseDown)];
        [wave mouseUp:event(wave, point, NSEventTypeLeftMouseUp)]; finish();
        check(editor.state.volume.points.size() == 1 && editor.state.volume.points[0].value == 0,
              "single click adds a node without changing the existing gain");
        [wave mouseDown:event(wave, point, NSEventTypeLeftMouseDown)];
        point.y = [wave volumeY:-6 lane:0];
        [wave mouseDragged:event(wave, point, NSEventTypeLeftMouseDragged)];
        pump(.7);
        check(self.playing && generation == token && std::abs(loudnessReading.momentary + 26) < .2,
              "node drag keeps audio running and loudness responds to live draft");
        [wave mouseUp:event(wave, point, NSEventTypeLeftMouseUp)]; finish();
        [wave automationCursor:NSEventModifierFlagOption];
        check(NSCursor.currentCursor == automationEraserCursor(), "Option immediately selects eraser cursor");
        [wave mouseDown:event(wave, point, NSEventTypeLeftMouseDown, NSEventModifierFlagOption)];
        [wave mouseUp:event(wave, point, NSEventTypeLeftMouseUp, NSEventModifierFlagOption)]; finish();
        pump(.6);
        check(editor.state.volume.points.empty() && self.playing && generation == token &&
                  std::abs(loudnessReading.momentary + 20) < .2,
              "Option-click deletes node without stopping and restores audible gain");
        auto revision = editor.state.audio.revision;
        NSPoint blank = NSMakePoint(point.x + 80, 60);
        [wave mouseDown:event(wave, blank, NSEventTypeLeftMouseDown, NSEventModifierFlagOption)];
        [wave mouseUp:event(wave, blank, NSEventTypeLeftMouseUp, NSEventModifierFlagOption)];
        check(editor.state.audio.revision == revision && self.playing && generation == token,
              "eraser on blank space neither edits nor stops playback");
        [wave automationCursor:0];
        check(NSCursor.currentCursor != automationEraserCursor(), "releasing Option restores normal cursor");
        [self command:@20];
        check(editor.state.volume.points.size() == 1 && std::abs(editor.state.volume.points[0].value + 6) < 1e-6,
              "one undo restores deleted compensation node and audio");
        [self command:@21];
        check(editor.state.volume.points.empty(), "one redo deletes the node again");
        [self command:@30]; pump(3.3);
        check(std::isfinite(loudnessReading.shortTerm), "short-term reading becomes available after three seconds");
        [self command:@35]; pump(.1); auto held = loudnessReading;
        pump(.2);
        check(self.paused && loudnessReading.seconds == held.seconds, "pause retains loudness without accumulating silence");
        [self.root.loudnessView resetReading:nil];
        check(loudnessReading.seconds == 0 && !std::isfinite(loudnessReading.integrated),
              "reset button clears held readings without changing transport");
        [self command:@35]; pump(.65);
        check(loudnessReading.epoch == loudnessDisplayEpoch && loudnessReading.seconds < 1 &&
                  std::isfinite(loudnessReading.momentary), "reset ignores queued old statistics after resume");
        check(snapshot(@"loudness-single.png"), "native single-track loudness screenshot");
        [self stop];

        [self showParallel]; [self.root layoutSubtreeIfNeeded];
        branchStems = std::make_shared<BranchStems>();
        for (auto &stem : *branchStems) stem = parallelSource.samples(parallelRange);
        [self playFrom:parallelRange.begin range:parallelRange document:parallelSource preview:YES pendingKeys:NO];
        pump(.65); token = generation;
        SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[0];
        NSPoint bp = NSMakePoint([row.canvas xAt:48000], [row.canvas yAt:0]);
        [row.canvas mouseDown:event(row.canvas, bp, NSEventTypeLeftMouseDown)];
        [row.canvas mouseUp:event(row.canvas, bp, NSEventTypeLeftMouseUp)];
        check(branchGraph.tracks[0].gain.points.size() == 1 && self.playing && generation == token,
              "branch single click adds node without interrupting playback");
        [row.canvas automationCursor:NSEventModifierFlagOption];
        check(NSCursor.currentCursor == automationEraserCursor(), "branch uses the same Option eraser");
        [row.canvas mouseDown:event(row.canvas, bp, NSEventTypeLeftMouseDown, NSEventModifierFlagOption)];
        [row.canvas mouseUp:event(row.canvas, bp, NSEventTypeLeftMouseUp, NSEventModifierFlagOption)];
        check(branchGraph.tracks[0].gain.points.empty() && self.playing && generation == token,
              "branch Option-click removes only the node while playing");
        bp.y += 22;
        [row.canvas mouseDown:event(row.canvas, bp, NSEventTypeLeftMouseDown, NSEventModifierFlagOption)];
        [row.canvas mouseUp:event(row.canvas, bp, NSEventTypeLeftMouseUp, NSEventModifierFlagOption)];
        check(branchGraph.tracks[0].gain.points.empty() && generation == token && self.playing,
              "branch eraser on blank space is inert");
        branchGraph.tracks[0].faderDB = -6; [self branchChanged]; pump(.7);
        check(std::abs(loudnessReading.momentary + 26) < .2, "branch meter follows summed post-fader audio");
        check(!self.root.loudnessView.hidden && NSMaxX(self.branchWorkspace.frame) <= NSMinX(self.root.loudnessView.frame),
              "persistent right meter does not overlap branch workspace");
        check(snapshot(@"loudness-branches.png"), "native three-track loudness screenshot");
        [self cancelParallel:nil];
        [self.window setContentSize:NSMakeSize(1080, 700)]; [self.root layoutSubtreeIfNeeded];
        check(NSMaxX(self.root.inspectorScroll.frame) <= NSMinX(self.root.loudnessView.frame) &&
                  self.root.wave.frame.size.width >= 600, "minimum window retains waveform, inspector and meter");
        check(snapshot(@"loudness-compact.png"), "compact window screenshot");
        std::cout << "LOUDNESS CONTROL CHECKS PASSED: " << count << std::endl;
        self.allowQuit = YES; [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "LOUDNESS CONTROL FAIL after " << count << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
