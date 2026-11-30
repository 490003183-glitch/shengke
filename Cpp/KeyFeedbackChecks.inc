// Only the deleted-edge, context-action ordering and staged audition feedback.
#include <iostream>
@implementation SKApp (KeyFeedbackChecks)
- (void)runKeyFeedbackChecks {
    int count = 0;
    auto check = [&](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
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
    auto mouse = [&](Frame frame, NSEventType type) {
        NSPoint p = NSMakePoint([self.root.wave xAt:frame], 16);
        return [NSEvent mouseEventWithType:type
                                  location:[self.root.keyLane convertPoint:p toView:nil]
                             modifierFlags:0
                                 timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:self.window.windowNumber
                                   context:nil
                               eventNumber:1
                                clickCount:1
                                  pressure:1];
    };
    auto snapshot = [&](NSView *view, NSString *name) {
        [view layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                  stringByAppendingPathComponent:name]
                   atomically:YES],
              "feedback screenshot captured");
    };
    @try {
        try {
            check(self.renderPath != nil, "notes and settings are isolated");
            self.root.keyLane.dragRegion = UINT64_MAX;
            self.root.keyLane.draggingRight = YES;
            auto oldRevision = editor.state.audio.revision;
            auto beforeStale = editor.state.audio.keys.regions.size();
            [self.root.keyLane mouseDragged:mouse(48000, NSEventTypeLeftMouseDragged)];
            [self.root.keyLane mouseUp:mouse(48000, NSEventTypeLeftMouseUp)];
            check(!self.root.keyLane.dragRegion && editor.state.audio.revision == oldRevision &&
                      editor.state.audio.keys.regions.size() == beforeStale,
                  "a region replaced during drag completes without exception or edits");
            if ([NSProcessInfo.processInfo.arguments containsObject:@"--key-edge-lifetime-only"]) {
                std::cout << "KEY EDGE LIFETIME CHECKS PASSED: " << count << std::endl;
                self.allowQuit = YES;
                [NSApp terminate:nil];
                return;
            }
            self.muted = YES;
            constexpr Frame span = 96000;
            std::vector<float> samples(span * 3 * 2);
            for (Frame i = 0; i < span * 3; ++i) {
                double hz = i < span ? 220 : i < span * 2 ? 330 : 440;
                samples[i * 2] = .3 * std::sin(i * hz * 6.283185307179586 / 48000);
                samples[i * 2 + 1] = .2 * std::sin(i * hz * 6.283185307179586 / 48000 + .2);
            }
            auto fixture = Document::from(48000, 2, samples);
            fixture.keys.analysed = true;
            fixture.keys.regions = {{{0, span}, {0, false}, 1, true, 1001},
                                    {{span, span * 2}, {5, false}, 1, true, 1002},
                                    {{span * 2, span * 3}, {7, false}, 1, true, 1003}};
            setKeyTarget(fixture, 1001, parseKeyTarget("+12"));
            auto gap = fixture;
            deleteKeyRegion(gap, 1002);
            deleteKeyRegion(gap, 1003);
            editor.load(gap);
            [self showKeyAnalysis];
            [self chooseKeyRegion:1001];
            [self.root layoutSubtreeIfNeeded];
            BOOL right = NO;
            check([self.root.keyLane boundaryAt:NSMakePoint([self.root.wave xAt:span], 16)
                                          right:&right] == 0 &&
                      right,
                  "remaining last region has a draggable right edge");
            [self.root.keyLane mouseDown:mouse(span, NSEventTypeLeftMouseDown)];
            [self.root.keyLane mouseDragged:mouse(span + 48000, NSEventTypeLeftMouseDragged)];
            check(self.root.keyLane.dragRegion == 1001 &&
                      self.root.keyLane.dragBoundary == span + 48000,
                  "native mouse drag follows the formerly locked outer edge");
            [self.root.keyLane mouseUp:mouse(span + 48000, NSEventTypeLeftMouseUp)];
            check(editor.state.audio.keys.regions[0].range.end == span + 48000 &&
                      editor.state.audio.keys.excluded[0].begin == span + 48000 &&
                      editor.state.audio.keys.excluded[0].end == span * 3,
                  "extension reclaims only the explicit added range and preserves the remaining "
                  "exclusion");
            check(editor.state.audio.samples({0, fixture.frames()}) == samples &&
                      editor.state.audio.keys.regions[0].target &&
                      editor.state.audio.keys.regions[0].confirmed,
                  "boundary edit preserves audio, target and region identity");
            check(self.playing && self.previewing && origin == span + 48000 &&
                      playRange.size() == 48000,
                  "boundary release retains the one-second audition");
            check(std::abs(playback.samples({playRange.end - 1, playRange.end})[0]) < 1e-7,
                  "boundary audition retains its 100 ms fade-out");
            [self stop];
            editor.undo();
            check(editor.state.audio.keys.regions[0].range.end == span &&
                      editor.state.audio.keys.excluded[0].begin == span,
                  "one undo restores both boundary and exclusion");
            editor.redo();
            auto automatic = fixture.keys;
            auto reapplied =
                preserveConfirmed(automatic, editor.state.audio.keys, fixture.frames());
            check(reapplied.regions.size() == 1 && reapplied.regions[0].range.end == span + 48000,
                  "reanalysis preserves the manually resized block without recreating the deleted "
                  "tail");
            [self.root.keyLane mouseDown:mouse(0, NSEventTypeLeftMouseDown)];
            check(self.root.keyLane.dragRegion == 1001 && !self.root.keyLane.draggingRight,
                  "the first region's left outer edge is also draggable");
            [self.root.keyLane mouseDragged:mouse(24000, NSEventTypeLeftMouseDragged)];
            [self.root.keyLane mouseUp:mouse(24000, NSEventTypeLeftMouseUp)];
            [self stop];
            check(editor.state.audio.keys.regions[0].range.begin == 24000 &&
                      editor.state.audio.keys.excluded.front().end == 24000,
                  "shrinking an outer edge leaves an excluded gap");
            snapshot(self.root, @"key-free-edges.png");
            auto separated = fixture;
            deleteKeyRegion(separated, 1002);
            check(clampKeyBoundary(separated, 1001, span * 3, true) == span * 2 &&
                      clampKeyBoundary(separated, 1003, -1, false) == span,
                  "gap edges stop at the next block without swallowing it");
            sk::moveKeyBoundary(separated, 1001, span * 2, true);
            check(separated.keys.excluded.empty() &&
                      separated.keys.regions[1].range.begin == span * 2,
                  "explicit extension can close a gap exactly");
            sk::moveKeyBoundary(separated, 1001, span * 2 + 24000, true);
            check(separated.keys.regions[0].range.end == span * 2 + 24000 &&
                      separated.keys.regions[1].range.begin == span * 2 + 24000,
                  "a shared boundary still moves both neighbors together");
            check(clampKeyBoundary(separated, 1001, -1, true) == 1 &&
                      clampKeyBoundary(separated, 1001, span * 4, true) == span * 3 - 1,
                  "shared bounds keep both regions nonempty");
            auto numeric = gap;
            confirmKeyRegion(numeric, 1001, {0, false}, {0, span + 48000});
            check(numeric.keys.regions.size() == 1 &&
                      numeric.keys.regions[0].range.end == span + 48000 &&
                      numeric.keys.excluded[0].begin == span + 48000,
                  "numeric endpoint correction can also extend into a deleted gap");

            editor.load(fixture);
            [self refresh];
            [self chooseKeyRegion:1001];
            [self.root.keyLane rightMouseDown:mouse(48000, NSEventTypeRightMouseDown)];
            NSButton *remove = nil;
            for (NSView *view in self.keyTargetPopover.contentViewController.view.subviews)
                if ([view isKindOfClass:NSButton.class] &&
                    [((NSButton *)view).title isEqualToString:@"删除识别区"])
                    remove = (NSButton *)view;
            check(self.keyTargetPopover.shown && remove &&
                      NSMaxY(remove.frame) < NSMinY(self.keyTargetField.frame),
                  "delete recognition is the top action in the real context popover");
            snapshot(self.keyTargetPopover.contentViewController.view, @"key-delete-first.png");
            [remove performClick:nil];
            check(editor.state.audio.keys.regions.size() == 2 &&
                      editor.state.audio.keys.excluded[0].end == span,
                  "top delete action still excludes only the clicked block");
            [self stop];
            std::cout << "KEY EDGE/CONTEXT CHECKS PASSED: " << count << std::endl;
            // Audition now streams; its native buffers and application semantics have a focused
            // suite.
            [self runKeyStreamingChecks];
        } catch (const std::exception &e) {
            std::cerr << "KEY FEEDBACK FAIL after " << count << ": " << e.what() << std::endl;
            std::exit(1);
        }
    } @catch (NSException *e) {
        std::cerr << "KEY FEEDBACK EXCEPTION: " << str(e.reason) << std::endl;
        std::exit(1);
    }
}
@end
