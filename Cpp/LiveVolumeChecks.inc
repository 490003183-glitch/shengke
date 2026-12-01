@implementation SKApp (LiveVolumeChecks)
- (void)runLiveVolumeChecks {
    int count = 0;
    auto check = [&](bool condition, const char *name) {
        if (!condition)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
    };
    auto pump = [](double seconds) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (end.timeIntervalSinceNow > 0)
            [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.003]];
    };
    auto finish = [&] {
        for (int i = 0; i < 2000 && self.volumeCommitPending; ++i)
            pump(.003);
        check(!self.volumeCommitPending, "background compensation completed");
    };
    auto tail = [&] {
        if (volumeScheduledSamples.size() < 1024)
            throw std::runtime_error("no scheduled audio");
        return std::vector<float>(volumeScheduledSamples.end() - 1024,
                                  volumeScheduledSamples.end());
    };
    auto imageData = [](NSView *view) {
        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    };
    try {
        check(self.renderPath != nil, "isolated settings and notes");
        [self stop];
        self.muted = YES;
        self.loop = NO;
        std::vector<float> dc(48000 * 2);
        for (size_t i = 0; i < dc.size(); i += 2) {
            dc[i] = .25f;
            dc[i + 1] = .125f;
        }
        auto second = Document::from(48000, 2, dc);
        auto audio = second;
        for (int i = 1; i < 30; ++i)
            audio.pieces.push_back(second.pieces[0]);
        editor.load(audio);
        [self refresh];
        [self.root layoutSubtreeIfNeeded];
        SKWave *wave = self.root.wave;
        auto event = [&](NSEventType type, double db, NSInteger clicks = 1) {
            return
                [NSEvent mouseEventWithType:type
                                   location:[wave convertPoint:NSMakePoint([wave xAt:48000],
                                                                           [wave volumeY:db lane:0])
                                                        toView:nil]
                              modifierFlags:0
                                  timestamp:0
                               windowNumber:self.window.windowNumber
                                    context:nil
                                eventNumber:1
                                 clickCount:clicks
                                   pressure:1];
        };
        [self command:@30];
        pump(.08);
        uint64_t token = generation;
        Frame start = origin;
        auto oldPlayer = self.player;
        Frame oldCursor = self.playhead;
        NSData *before = imageData(wave), *overviewBefore = imageData(self.root.overview);
        [wave mouseDown:event(NSEventTypeLeftMouseDown, 0)];
        [wave mouseDragged:event(NSEventTypeLeftMouseDragged, -6)];
        pump(.09);
        check(self.playing && self.player.isPlaying && generation == token && origin == start &&
                  self.player == oldPlayer && self.playhead > oldCursor,
              "drag keeps player sample clock cursor and generation running");
        auto samples = tail();
        double expected = .25 * std::pow(10., -6. / 20);
        check(std::abs(samples[0] - expected) < 1e-6 &&
                  std::abs(samples[1] * 2 - samples[0]) < 1e-7,
              "actual scheduled audio follows draft with stereo linkage");
        check(editor.state.audio.revision == audio.revision && !editor.canUndo(),
              "drag does not submit intermediate edits");
        check(![before isEqual:imageData(wave)] &&
                  ![overviewBefore isEqual:imageData(self.root.overview)],
              "waveform and overview both redraw from live draft");
        for (int i = 0; i < 12; ++i) {
            [wave mouseDragged:event(NSEventTypeLeftMouseDragged, -6 - i * .5)];
            pump(.015);
            if (!self.playing || !self.player.isPlaying || generation != token)
                throw std::runtime_error("playback stopped during repeated drag");
        }
        check(true, "repeated mouse updates keep transport uninterrupted");
        [wave mouseUp:event(NSEventTypeLeftMouseUp, -11.5)];
        check(self.volumeCommitPending && self.playing && generation == token,
              "mouse-up starts background commit without stopping playback");
        finish();
        pump(.08);
        check(volumeRenderedOffMain && self.playing && generation == token && origin == start,
              "render and undo commit leave player and origin untouched");
        check(editor.canUndo() && editor.state.audio.frames() == audio.frames() &&
                  std::abs(tail()[0] - editor.state.audio.samples({48000, 48001})[0]) < 1e-6,
              "committed audio equals settled live audio without double gain");
        auto result = editor.state.audio;
        auto path = std::filesystem::path(str(self.renderPath)).parent_path() / "live-volume.wav";
        writeAudio(result, path, Encoding::pcm(48000, 2, 32, true), nullptr, true);
        check(readAudio(path).samples({0, result.frames()}) == result.samples({0, result.frames()}),
              "saved float WAV matches committed live edit");
        [self command:@20];
        check(editor.state.audio.revision == audio.revision && !editor.canUndo(),
              "one undo reverses the whole gesture");
        [self command:@21];
        check(editor.state.audio.revision == result.revision, "redo restores completed gesture");
        [self command:@30];
        pump(.06);
        token = generation;
        [wave resetVolume:nil];
        auto metadata = editor.state.audio;
        metadata.revision = Document().revision;
        metadata.markers.push_back({1234, "during render"});
        editor.commit(metadata, editor.state.selection, "metadata callback");
        finish();
        check(editor.state.audio.markers.back().name == "during render",
              "background commit preserves concurrent metadata results");
        pump(.08);
        check(self.playing && generation == token && std::abs(tail()[0] - .25) < 1e-6,
              "reset compensation is audible without stop");
        [self command:@35];
        [wave mouseDown:event(NSEventTypeLeftMouseDown, 0)];
        [wave mouseDragged:event(NSEventTypeLeftMouseDragged, -96)];
        [wave mouseUp:event(NSEventTypeLeftMouseUp, -96)];
        finish();
        check(self.paused && !self.playing && !self.player.isPlaying && generation == token,
              "editing while paused does not auto-start transport");
        [self command:@35];
        pump(.10);
        auto silent = tail();
        check(std::all_of(silent.begin(), silent.end(), [](float v) { return v == 0; }),
              "minus infinity produces actual silence");
        [wave mouseDown:event(NSEventTypeLeftMouseDown, -96)];
        [wave mouseDragged:event(NSEventTypeLeftMouseDragged, 0)];
        pump(.10);
        check(self.playing && generation == token && std::abs(tail()[0] - .25) < 1e-6,
              "raising a silent curve recovers original signal without division");
        [wave mouseUp:event(NSEventTypeLeftMouseUp, 0)];
        finish();
        [self stop];

        // Check the actual smoothing ramp on the common reader, including overlapping reads.
        LiveVolume reader(second, {});
        reader.read({0, 512});
        AutomationCurve low;
        low.value = -12;
        reader.setCurve(low);
        auto ramp = reader.read({512, 1536});
        auto overlap = reader.read({700, 900});
        check(std::equal(overlap.begin(), overlap.end(), ramp.begin() + (700 - 512) * 2),
              "overlapping pitch dry/input reads use identical transition samples");
        float jump = 0;
        for (size_t i = 2; i < ramp.size(); i += 2)
            jump = std::max(jump, std::abs(ramp[i] - ramp[i - 2]));
        check(jump < .001 && std::abs(ramp.back() - .125 * std::pow(10., -.6)) < 1e-6,
              "10-ms gain transition is continuous and reaches target");
        for (int i = 0; i < 2000; ++i) {
            low.value = i % 2 ? -12 : 0;
            reader.setCurve(low);
        }
        check(reader.read({1536, 2560}).size() == 2048,
              "paused rapid updates coalesce bounded transition history");

        editor.load(audio);
        editor.select({0, 256});
        self.loop = YES;
        [self command:@30];
        pump(.05);
        token = generation;
        [wave mouseDown:event(NSEventTypeLeftMouseDown, 0)];
        [wave mouseDragged:event(NSEventTypeLeftMouseDragged, -6)];
        pump(.08);
        check(self.playing && generation == token && std::abs(tail()[0] - expected) < 1e-6,
              "short loop continues and accepts live curve changes");
        [wave mouseUp:event(NSEventTypeLeftMouseUp, -6)];
        finish();
        [self stop];
        self.loop = NO;

        // Pending transposition must read compensation BEFORE Stretch and the limiter.
        std::vector<float> tone(48000 * 8 * 2);
        for (size_t i = 0; i < tone.size() / 2; ++i) {
            tone[i * 2] = .2 * std::sin(i * 440 * 6.283185307179586 / 48000);
            tone[i * 2 + 1] = tone[i * 2] * .5;
        }
        auto music = Document::from(48000, 2, tone);
        music.keys.analysed = true;
        music.keys.regions = {{{0, music.frames()}, {0, false}, 1, true, 1, KeyTarget{-1, 2}}};
        editor.load(music);
        [self refresh];
        [self command:@30];
        for (int i = 0; i < 1000 && !keyPlaybackStarted; ++i)
            pump(.004);
        check(keyPlaybackStarted && self.playing && liveVolume,
              "pending-key playback uses live source reader");
        token = generation;
        auto stream = keyStream;
        [wave mouseDown:event(NSEventTypeLeftMouseDown, 0)];
        [wave mouseDragged:event(NSEventTypeLeftMouseDragged, 18)];
        keyScheduledSamples.clear();
        pump(.65);
        check(self.playing && keyStream == stream && generation == token,
              "live compensation retains pitch processor and transport state");
        float peak = 0;
        for (float v : keyScheduledSamples)
            peak = std::max(peak, std::abs(v));
        check(peak > .4 && peak <= pitchPeakCeiling + 1e-5,
              "amplified pitch input remains limited instead of boosting protected output");
        [wave mouseUp:event(NSEventTypeLeftMouseUp, 18)];
        finish();
        check(self.playing && keyStream == stream && generation == token,
              "pitch playback also survives final background commit");
        [self stop];
        auto png = imageData(self.root);
        check([png writeToFile:self.renderPath atomically:YES], "native final waveform screenshot");
        std::cout << "LIVE VOLUME CHECKS PASSED: " << count << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "LIVE VOLUME FAIL after " << count << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
