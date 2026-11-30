#include <chrono>
#include <iostream>
@implementation SKApp (KeyStreamingChecks)
- (void)runKeyStreamingChecks {
    int checks = 0;
    auto check = [&](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++checks << " " << name << std::endl;
    };
    auto pump = [](double seconds) {
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (end.timeIntervalSinceNow > 0) {
            NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate dateWithTimeIntervalSinceNow:.005]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
            if (e)
                [NSApp sendEvent:e];
        }
    };
    auto ready = [&] {
        for (int i = 0; i < 600 && !keyPlaybackStarted; ++i)
            pump(.005);
        if (!keyPlaybackStarted || self.window.attachedSheet)
            throw std::runtime_error("stream did not start");
    };
    auto frequency = [](const std::vector<float> &v, double rate) {
        int rises = 0;
        for (size_t i = 2; i < v.size(); i += 2)
            rises += v[i - 2] <= 0 && v[i] > 0;
        return rises * rate / (v.size() / 2);
    };
    auto difference = [](const std::vector<float> &a, const std::vector<float> &b) {
        if (a.size() != b.size())
            return 100.f;
        float error = 0;
        for (size_t i = 0; i < a.size(); ++i)
            error = std::max(error, std::abs(a[i] - b[i]));
        return error;
    };
    @try {
        try {
            check(self.renderPath != nil, "isolated notes and settings");
            self.muted = YES;
            self.loop = NO;
            constexpr Frame rate = 48000;
            std::vector<float> tone(rate * 2);
            for (Frame i = 0; i < rate; ++i) {
                tone[i * 2] = .25 * std::sin(i * 220 * 6.283185307179586 / rate);
                tone[i * 2 + 1] = .18 * std::sin(i * 220 * 6.283185307179586 / rate + .2);
            }
            auto second = Document::from(rate, 2, tone);
            auto longSong = second;
            longSong.pieces.clear();
            for (int i = 0; i < 180; ++i)
                longSong.pieces.push_back(second.pieces.front());
            longSong.keys.analysed = true;
            longSong.keys.regions = {
                {{0, rate * 120}, {0, false}, 1, true, 7001, KeyTarget{-1, 12}},
                {{rate * 135, rate * 170}, {0, false}, 1, true, 7002, KeyTarget{-1, -12}}};
            longSong.keys.excluded = {{rate * 120, rate * 135}};
            const Frame cursor = rate * 118;
            if ([NSProcessInfo.processInfo.arguments containsObject:@"--transport-tail-only"]) {
                editor.load(longSong);
                [self select:{cursor, cursor + rate}];
                editor.pendingDB = -6;
                [self auditionSelectedKey:nil];
                ready();
                [self flushGain];
                ready();
                check(self.previewing && keyStream && keyAuditionOrigin == cursor &&
                          playback.revision == editor.state.audio.revision && editor.pendingDB == 0,
                      "gain commit preserves sidebar streaming mode and return cursor");
                PitchStream expected(editor.state.audio, pendingKeyPlan(editor.state.audio));
                check(difference(keyScheduledSamples,
                                 expected.render(
                                     {origin, origin + Frame(keyScheduledSamples.size() / 2)})) <
                          .0001,
                      "sidebar gain commit plays the updated snapshot exactly once");
                [self command:@33];
                ready();
                check(self.previewing && keyStream && keyAuditionOrigin == cursor,
                      "loop toggle retains sidebar target processing and audition origin");
                [self stop];
                self.loop = NO;
                check(self.playhead == cursor, "sidebar gain commit retains stop return position");
                [self command:@30];
                [self command:@35];
                pump(.15);
                check(self.paused && !self.playing && !self.player.isPlaying &&
                          self.playhead == cursor,
                      "pausing during initial render does not auto-start playback");
                [self command:@35];
                ready();
                check(self.playing && self.player.isPlaying,
                      "resume after startup buffering starts prepared audio");
                [self stop];
                editor.viewStart = cursor - rate;
                editor.viewLength = rate * 4;
                [self refresh];
                NSPoint p = NSMakePoint([self.root.wave xAt:cursor], 80);
                Frame expectedCursor = [self.root.wave frameAt:p.x];
                NSEvent *click =
                    [NSEvent mouseEventWithType:NSEventTypeRightMouseDown
                                       location:[self.root.wave convertPoint:p toView:nil]
                                  modifierFlags:0
                                      timestamp:0
                                   windowNumber:self.window.windowNumber
                                        context:nil
                                    eventNumber:1
                                     clickCount:1
                                       pressure:1];
                [self.root.wave rightMouseDown:click];
                ready();
                check(keyStream && !self.previewing && origin == expectedCursor,
                      "waveform right-click audition also uses target streaming");
                [self stop];
                [self playFrom:rate * 120 - 1
                         range:{rate * 120 - 1, rate * 120}
                      document:longSong
                       preview:NO];
                pump(.25);
                check(!self.playing && !keyStream && outstanding == 0,
                      "single-frame selection drains and stops without a stalled renderer");
                [self showKeyAnalysis];
                [self refresh];
                [self.root layoutSubtreeIfNeeded];
                [self.root.inspectorScroll.contentView scrollToPoint:NSMakePoint(0, 210)];
                [self.root.inspectorScroll
                    reflectScrolledClipView:self.root.inspectorScroll.contentView];
                NSBitmapImageRep *rep =
                    [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
                [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:rep];
                check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                          writeToFile:self.renderPath
                           atomically:YES],
                      "streaming sidebar description captured");
                std::cout << "KEY TRANSPORT TAIL CHECKS PASSED: " << checks << std::endl;
                self.allowQuit = YES;
                [NSApp terminate:nil];
                return;
            }
            PitchStream late(longSong, pendingKeyPlan(longSong));
            check(late.processedFrames() == 0, "renderer construction does no whole-region DSP");
            auto startTime = std::chrono::steady_clock::now();
            auto first = late.render({cursor, cursor + 4096});
            auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                startTime)
                          .count();
            std::cout << "First 4096 frames at 118s: " << ms << " ms; processed "
                      << late.processedFrames() << " frames" << std::endl;
            check(late.processedFrames() < rate && std::abs(frequency(first, rate) - 440) < 15,
                  "late seek warms near cursor only and produces shifted audio");
            auto next = late.render({cursor + 4096, cursor + 8192});
            auto joined = first;
            joined.insert(joined.end(), next.begin(), next.end());
            PitchStream one(longSong, pendingKeyPlan(longSong));
            check(difference(joined, one.render({cursor, cursor + 8192})) < .0001,
                  "state continues across blocks without artificial block-edge fades");
            check(late.render({rate * 125, rate * 125 + 4096}) ==
                      longSong.samples({rate * 125, rate * 125 + 4096}),
                  "deleted recognition gap is bit-exact dry audio");
            check(std::abs(frequency(late.render({rate * 150, rate * 150 + 24000}), rate) - 110) <
                      3,
                  "seek to a different target uses its own semitone shift");
            check(late.render({rate * 175, rate * 175 + 4096}) ==
                      longSong.samples({rate * 175, rate * 175 + 4096}),
                  "untargeted tail remains bit-exact dry audio");
            bool cancelled = false;
            try {
                late.render({cursor, cursor + 4096}, [] { return true; });
            } catch (const std::exception &) {
                cancelled = true;
            }
            check(cancelled, "cancel interrupts DSP before preparing more audio");

            auto shortSong = longSong.crop({0, rate * 6});
            shortSong.keys.regions = {
                {{rate / 2, rate * 2}, {0, false}, 1, true, 7001, KeyTarget{-1, 12}},
                {{rate * 3, rate * 5}, {0, false}, 1, true, 7002, KeyTarget{-1, -12}}};
            shortSong.keys.excluded = {{rate * 2, rate * 3}};
            auto shortPlan = pendingKeyPlan(shortSong);
            auto applied = transposePlan(shortSong, shortPlan);
            PitchStream whole(shortSong, shortPlan);
            std::vector<float> streamed;
            for (Frame at = 0; at < shortSong.frames(); at += 2048) {
                auto b = whole.render({at, std::min(at + 2048, shortSong.frames())});
                streamed.insert(streamed.end(), b.begin(), b.end());
            }
            float error = difference(streamed, applied.samples({0, applied.frames()}));
            std::cout << "Continuous stream vs offline max error: " << error << std::endl;
            check(error < .0001,
                  "continuous streaming matches offline targets and real 15ms boundaries");

            editor.load(longSong);
            [self select:{cursor, cursor}];
            auto revision = editor.state.audio.revision;
            bool undoBefore = editor.canUndo();
            startTime = std::chrono::steady_clock::now();
            [self command:@30];
            check(self.playing && !self.busy && keyStream && origin == cursor && [self canEdit],
                  "normal play/space selects streaming automatically without a blocking task");
            ready();
            std::cout << "Native playback ready: "
                      << std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - startTime)
                             .count()
                      << " ms" << std::endl;
            check(keyRenderedOffMain && self.engine.isRunning &&
                      keyStream->processedFrames() < rate * 2 &&
                      std::abs(frequency(keyScheduledSamples, rate) - 440) < 10,
                  "actual player receives shifted buffers from worker with bounded lookahead");
            check(editor.state.audio.revision == revision && editor.canUndo() == undoBefore &&
                      pendingKeyPlan(editor.state.audio).size() == 2,
                  "normal streaming changes neither source, targets nor undo history");
            [self command:@35];
            check(self.paused && !self.playing, "pause holds streaming transport");
            [self command:@35];
            check(self.playing && !self.paused, "resume continues queued streaming audio");
            auto oldCancel = keyPlaybackCancellation;
            [self stop];
            pump(.03);
            check(oldCancel->load() && !keyStream && !self.playing && outstanding == 0 &&
                      self.playhead == cursor,
                  "stop cancels render and late callbacks cannot restart playback");

            self.playhead = cursor + rate / 2;
            [self auditionSelectedKey:nil];
            ready();
            check(self.previewing && origin == cursor + rate / 2 && keyAuditionOrigin &&
                      std::abs(frequency(keyScheduledSamples, rate) - 440) < 10,
                  "sidebar audition shares streaming and starts at actual cursor");
            [self stop];
            check(self.playhead == cursor + rate / 2, "sidebar stop returns to audition origin");
            [self select:{rate * 125, rate * 125}];
            [self command:@30];
            ready();
            check(keyScheduledSamples ==
                          longSong.samples(
                              {rate * 125, rate * 125 + Frame(keyScheduledSamples.size() / 2)}) &&
                      keyStream->processedFrames() == 0,
                  "ordinary playback in excluded gap does not process distant target regions");
            [self stop];

            [self select:{cursor, cursor + 960}];
            self.loop = YES;
            [self command:@30];
            ready();
            pump(.12);
            check(self.playing && keyStream && self.playhead >= cursor &&
                      self.playhead <= cursor + 960,
                  "short selection loop wraps without ending or losing streaming");
            [self stop];
            self.loop = NO;

            [self select:{cursor, cursor + rate}];
            editor.pendingDB = -6;
            [self command:@30];
            ready();
            auto trace = keyScheduledSamples;
            PitchStream gainReference(longSong, pendingKeyPlan(longSong), editor.state.selection,
                                      -6, editor.gainFadeMS);
            auto gainExpected = gainReference.render({cursor, cursor + Frame(trace.size() / 2)});
            check(difference(trace, gainExpected) < .0001,
                  "streaming keeps the current selection gain envelope");
            [self flushGain];
            ready();
            check(editor.pendingDB == 0 && playback.revision == editor.state.audio.revision &&
                      keyStream && self.playing,
                  "committing gain refreshes the playing snapshot without double gain");
            [self stop];

            editor.load(shortSong);
            [self select:{rate, rate}];
            [self command:@30];
            auto abandoned = keyPlaybackCancellation;
            [self stop];
            [self playFrom:rate * 4
                     range:{rate * 4, shortSong.frames()}
                  document:shortSong
                   preview:NO];
            ready();
            check(abandoned->load() && origin == rate * 4 &&
                      std::abs(frequency(keyScheduledSamples, rate) - 110) < 10,
                  "rapid seek discards old generation buffers and plays the new target");
            [self stop];
            [self playFrom:0 range:{0, rate} document:shortSong preview:YES];
            check(!keyStream && self.playing,
                  "other effect previews are not implicitly transposed twice");
            [self stop];
            [self executeKeyTargets:nil];
            for (int i = 0; self.busy && i < 600; ++i)
                pump(.01);
            check(!self.busy && pendingKeyPlan(editor.state.audio).empty() && editor.canUndo(),
                  "explicit execution still applies and clears pending targets");
            [self select:{rate, rate}];
            [self command:@30];
            check(!keyStream && self.playing,
                  "applied audio uses normal playback with no second transpose");
            [self stop];
            editor.undo();
            check(pendingKeyPlan(editor.state.audio).size() == 2 &&
                      editor.state.audio.samples({0, shortSong.frames()}) ==
                          shortSong.samples({0, shortSong.frames()}),
                  "one undo restores original audio and pending targets");
            [self showKeyAnalysis];
            [self refresh];
            [self.root layoutSubtreeIfNeeded];
            NSBitmapImageRep *rep =
                [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
            [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:rep];
            check([[rep representationUsingType:NSBitmapImageFileTypePNG
                                     properties:@{}] writeToFile:self.renderPath atomically:YES],
                  "native sidebar screenshot saved");
            std::cout << "KEY STREAMING CHECKS PASSED: " << checks << std::endl;
            self.allowQuit = YES;
            [NSApp terminate:nil];
        } catch (const std::exception &e) {
            std::cerr << "KEY STREAMING FAIL after " << checks << ": " << e.what() << std::endl;
            std::exit(1);
        }
    } @catch (NSException *e) {
        std::cerr << "KEY STREAMING EXCEPTION: " << str(e.reason) << std::endl;
        std::exit(1);
    }
}
@end
