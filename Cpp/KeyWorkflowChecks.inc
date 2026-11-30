// Focused coverage for the sidebar, staged targets and explicit pitch exclusions.
#include <iostream>
@implementation SKApp (KeyWorkflowChecks)
- (void)runKeyWorkflowChecks {
    int count = 0;
    auto check = [&](bool pass, const char *name) {
        if (!pass)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
    };
    auto pump = [](double seconds) {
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
    auto wait = [&] {
        for (int i = 0; (self.busy || self.analysingKeys) && i < 1500; ++i)
            pump(.02);
        check(!self.busy && !self.analysingKeys && !self.window.attachedSheet,
              "related worker completes without an error sheet");
    };
    auto mouse = [&](NSView *v, NSPoint p, NSEventType type) {
        return [NSEvent mouseEventWithType:type
                                  location:[v convertPoint:p toView:nil]
                             modifierFlags:0
                                 timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:self.window.windowNumber
                                   context:nil
                               eventNumber:1
                                clickCount:1
                                  pressure:1];
    };
    auto snapshot = [&](NSView *v, NSString *name) {
        [v layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
        [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                  stringByAppendingPathComponent:name]
                   atomically:YES],
              str(name).c_str());
    };
    try {
        self.muted = YES;
        check(self.renderPath != nil, "settings and notes isolated from user data");
        check(targetShift({9, true}, parseKeyTarget("1=F")) == 5 && numberedKey({9, true}) == "1=C",
              "numbered target uses relative major for minor sources");
        check(targetShift({6, true}, parseKeyTarget("1=C")) == 3 &&
                  parseKeyTarget("1=bb").numberedTonic == 10 &&
                  parseKeyTarget(" -3 ").semitones == -3,
              "enharmonic input and signed semitone parser");
        bool invalid = false, unknown = false;
        try {
            parseKeyTarget("1=Fjunk");
        } catch (...) {
            invalid = true;
        }
        try {
            targetShift({}, parseKeyTarget("1=F"));
        } catch (...) {
            unknown = true;
        }
        check(invalid && unknown && targetShift({}, parseKeyTarget("+2")) == 2,
              "invalid targets rejected and unknown Key allows explicit semitones");

        constexpr Frame span = 96000;
        std::vector<float> samples(size_t(span * 3) * 2);
        for (Frame f = 0; f < span * 3; ++f) {
            double hz = f < span ? 220 : f < span * 2 ? 330 : 440;
            samples[size_t(f) * 2] = .3 * std::sin(6.283185307179586 * hz * f / 48000);
            samples[size_t(f) * 2 + 1] = .2 * std::sin(6.283185307179586 * hz * f / 48000 + .1);
        }
        Document fixture = Document::from(48000, 2, samples);
        fixture.keys.analysed = true;
        fixture.keys.regions = {{{0, span}, {9, true}, .9, false, 7001},
                                {{span, span * 2}, {5, false}, .9, true, 7002},
                                {{span * 2, span * 3}, {7, false}, .9, true, 7003}};
        editor.load(fixture);
        [self command:@47];
        [self.root layoutSubtreeIfNeeded];
        check([self keyInspectorVisible] &&
                  self.root.inspectorScroll.documentView == self.keyInspector && !self.panelOpen &&
                  [self canEdit],
              "Key command selects a modeless sidebar");
        check(self.keyWindowField.doubleValue == 15 && self.keyMinimumField.doubleValue == 15,
              "both initial analysis values remain 15 seconds");
        auto openTarget = [&](Frame at) {
            [self.root.keyLane
                rightMouseDown:mouse(self.root.keyLane, NSMakePoint([self.root.wave xAt:at], 16),
                                     NSEventTypeRightMouseDown)];
            pump(.04);
        };
        openTarget(span / 2);
        check(self.keyTargetPopover.shown && targetKeyID == 7001 &&
                  editor.state.selection.size() == span,
              "right click opens target popover on the clicked region");
        self.keyTargetField.stringValue = @"1=F";
        [self.keyTargetField.window makeFirstResponder:nil];
        [self updateKeyTargetSummary];
        check(self.keyTargetSet.enabled &&
                  [self.keyTargetSummary.stringValue containsString:@"+5.00"],
              "popover previews the correct semitone shift");
        snapshot(self.keyTargetPopover.contentViewController.view, @"target-popover.png");
        [self.keyTargetSet performClick:nil];
        check(editor.state.audio.keys.regions[0].target && defaultTargetDo == 5 &&
                  editor.state.audio.revision == fixture.revision &&
                  editor.state.audio.samples({0, fixture.frames()}) == samples,
              "setting target stages metadata without touching audio");
        defaultTargetDo = -1;
        [self loadPreferences];
        check(defaultTargetDo == 5, "numbered target survives reloading settings");
        openTarget(span + span / 2);
        check([self.keyTargetField.stringValue isEqualToString:@"1=F"] &&
                  !editor.state.audio.keys.regions[1].target,
              "next region prefills default without automatic assignment");
        if ([NSProcessInfo.processInfo.arguments containsObject:@"--key-ui-only"]) {
            [self.keyTargetField.window makeFirstResponder:nil];
            self.keyTargetField.stringValue = @"+4";
            [self.keyTargetPopover close];
            check(!editor.state.audio.keys.regions[1].target && defaultTargetDo == 5,
                  "dismissing an edited target does not commit it or overwrite default");
            self.keyWindowField.stringValue = @"9";
            self.root.tabs.selectedSegment = 0;
            [self tabChanged:nil];
            self.root.tabs.selectedSegment = 2;
            [self tabChanged:nil];
            check(self.keyWindowField.doubleValue == 15 && !self.analysingKeys,
                  "tab reentry restores applied parameters instead of unapplied edits");
            snapshot(self.root, @"key-sidebar-final.png");
            [self.window setContentSize:NSMakeSize(1080, 700)];
            [self.root layoutSubtreeIfNeeded];
            snapshot(self.root, @"key-sidebar-minimum.png");
            [self.keyAudition scrollRectToVisible:self.keyAudition.bounds];
            snapshot(self.root, @"key-sidebar-correction.png");
            check(NSIntersectsRect(self.keyAudition.frame, self.keyInspector.visibleRect),
                  "final sidebar actions reachable at minimum size");
            std::cout << "Key UI-only checks: " << count << ", failures: 0" << std::endl;
            std::exit(0);
        }
        [self.keyTargetField.window makeFirstResponder:nil];
        [self setSelectedKeyTarget:nil];
        openTarget(span + span / 2);
        [self deleteSelectedKeyRegion:nil];
        check(
            editor.state.audio.keys.regions.size() == 2 &&
                editor.state.audio.keys.excluded.size() == 1 &&
                editor.state.audio.samples({0, fixture.frames()}) == samples,
            "delete recognition removes its target, leaves audio intact and creates an exclusion");
        editor.undo();
        check(editor.state.audio.keys.regions.size() == 3 &&
                  editor.state.audio.keys.regions[1].target &&
                  editor.state.audio.keys.excluded.empty(),
              "one undo restores the deleted region and its target");
        editor.redo();
        [self refresh];
        check([self.root.keyLane boundaryAt:NSMakePoint([self.root.wave xAt:span], 16)] == 0,
              "deleted gap exposes the remaining region's independently adjustable edge");
        openTarget(span * 2 + span / 2);
        [self.keyTargetField.window makeFirstResponder:nil];
        self.keyTargetField.stringValue = @"-3";
        [self setSelectedKeyTarget:nil];
        check(defaultTargetDo == 5 && pendingKeyPlan(editor.state.audio).size() == 2,
              "relative target does not overwrite the numbered default");
        snapshot(self.root, @"key-sidebar-staged.png");
        auto staged = editor.state.audio;
        auto automatic = fixture.keys;
        automatic.regions = {{{0, fixture.frames()}, {0, false}, .8, false, 8001}};
        auto reapplied = preserveConfirmed(automatic, staged.keys, fixture.frames());
        check(reapplied.regions.size() == 2 && reapplied.regions[0].id == 7001 &&
                  reapplied.regions[0].target && reapplied.regions[1].target &&
                  reapplied.excluded.size() == 1,
              "reanalysis preserves staged regions and never recreates deleted span");
        auto cropped = staged.crop({span / 2, span * 3});
        check(cropped.keys.excluded[0].begin == span / 2 &&
                  cropped.keys.excluded[0].end == span * 3 / 2,
              "exclusion follows cropped timeline");
        auto erased = erase(staged, {0, span / 2}).audio;
        check(erased.keys.excluded[0].begin == span / 2 &&
                  erased.keys.excluded[0].end == span * 3 / 2,
              "exclusion follows deleted audio timeline");
        auto all = allowedPitchPlan(staged, {{{0, fixture.frames()}, 2}});
        check(all.size() == 2 && all[0].range.end == span && all[1].range.begin == span * 2,
              "whole-song pitch plan excludes the removed interval");
        auto normalizedDoc = staged;
        for (auto &r : normalizedDoc.keys.regions) {
            r.confirmed = true;
            r.key.minor = false;
        }
        check(normalizeKeyPlan(normalizedDoc, {0, fixture.frames()}, {0, false}).size() == 2,
              "legacy normalization accepts intentional exclusion gaps");
        auto hole = normalizedDoc;
        hole.keys.excluded.clear();
        bool gapRejected = false;
        try {
            normalizeKeyPlan(hole, {0, fixture.frames()}, {0, false});
        } catch (...) {
            gapRejected = true;
        }
        check(gapRejected, "unexplained gaps still reject whole-song normalization");

        [self.root.keyExecute performClick:nil];
        check(self.busy && !self.root.keyExecute.enabled && ![self canEdit],
              "batch execute locks duplicate submissions and conflicting edits");
        wait();
        auto output = editor.state.audio;
        check(output.frames() == fixture.frames() && output.rate == fixture.rate &&
                  output.channels == 2,
              "batch retains duration, sample rate and stereo channels");
        check(output.samples({span, span * 2}) == fixture.samples({span, span * 2}),
              "excluded audio is bit-for-bit identical after Signalsmith processing");
        auto frequency = [](const Document &d, Range range) {
            auto v = d.samples(range);
            int rises = 0;
            for (size_t i = 2; i < v.size(); i += 2)
                if (v[i - 2] <= 0 && v[i] > 0)
                    ++rises;
            return rises / (range.size() / d.rate);
        };
        check(std::abs(frequency(output, {24000, 72000}) - 220 * std::pow(2., 5. / 12)) < 2 &&
                  std::abs(frequency(output, {span * 2 + 24000, span * 2 + 72000}) -
                           440 * std::pow(2., -3. / 12)) < 2,
              "actual audio pitches match each independent target");
        check(output.keys.regions[0].key == MusicalKey{2, true} &&
                  output.keys.regions[1].key == MusicalKey{4, false} &&
                  pendingKeyPlan(output).empty(),
              "mode preserved and executed targets cleared to prevent double shifting");
        check(output.samples({span * 2, span * 2 + 1}) ==
                      fixture.samples({span * 2, span * 2 + 1}) &&
                  output.samples({span - 1, span}) == fixture.samples({span - 1, span}),
              "processed edges retain existing smooth transition endpoints");
        editor.undo();
        check(editor.state.audio.samples({0, fixture.frames()}) == samples &&
                  pendingKeyPlan(editor.state.audio).size() == 2 &&
                  editor.state.audio.keys.excluded.size() == 1,
              "one undo restores all audio, staged targets and exclusions");
        auto global = transposePlan(staged, {{{0, fixture.frames()}, 2}});
        check(global.samples({span, span * 2}) == fixture.samples({span, span * 2}),
              "legacy whole-song transpose also leaves excluded samples untouched");
        auto none = staged;
        deleteKeyRegion(none, 7001);
        deleteKeyRegion(none, 7003);
        check(allowedPitchPlan(none, {{{0, fixture.frames()}, 2}}).empty() &&
                  transposePlan(none, {{{0, fixture.frames()}, 2}}).revision == none.revision,
              "all excluded means no DSP or audio revision");

        [self refresh];
        [self showKeyAnalysis];
        self.keyWindowField.stringValue = @"2";
        self.keyMinimumField.stringValue = @"1";
        check(editor.state.audio.keys.parameters.windowSeconds == 15 && !self.analysingKeys,
              "editing sidebar parameters does not analyse immediately");
        [self.keyApply performClick:nil];
        uint64_t token = keyGeneration;
        [self applyKeyAnalysis:nil];
        check(self.analysingKeys && keyGeneration == token && [self canEdit],
              "actual QM analysis prevents duplicates and leaves editing usable");
        wait();
        check(editor.state.audio.keys.regions.size() == 2 &&
                  editor.state.audio.keys.excluded.size() == 1 &&
                  pendingKeyPlan(editor.state.audio).size() == 2 &&
                  self.keyIndicator.doubleValue == 100,
              "actual reanalysis preserves staged regions and exclusion and completes progress");
        self.root.tabs.selectedSegment = 0;
        [self tabChanged:nil];
        [self showKeyAnalysis];
        check(self.keyWindowField.doubleValue == 2 && self.keyMinimumField.doubleValue == 1,
              "sidebar reopens with applied parameter values");
        [NSApp activateIgnoringOtherApps:YES];
        [self.window makeKeyAndOrderFront:nil];
        pump(.1);
        [self select:{0, span}];
        [self command:@30];
        [self.keyPiano
            mouseDown:mouse(self.keyPiano, NSMakePoint(10, 65), NSEventTypeLeftMouseDown)];
        pump(.15);
        check(referenceTone && referenceTone->renderedFrames() > 0 && referenceTone->note() == 0 &&
                  self.playing,
              "sidebar piano renders a reference tone alongside track playback");
        self.root.tabs.selectedSegment = 0;
        [self tabChanged:nil];
        pump(.35);
        check(referenceTone->note() == -1 && !self.referenceEngine.running && self.playing,
              "leaving sidebar releases reference tone without stopping track");
        [self stop];
        editor.load(fixture);
        [self showKeyAnalysis];
        openTarget(span / 2);
        check([self.keyTargetField.stringValue isEqualToString:@"1=F"] &&
                  pendingKeyPlan(editor.state.audio).empty() &&
                  editor.state.audio.keys.excluded.empty(),
              "another song inherits only default input, not targets or exclusions");
        [self.keyTargetPopover close];
        [self.window setContentSize:NSMakeSize(1080, 700)];
        [self.root layoutSubtreeIfNeeded];
        snapshot(self.root, @"key-sidebar-minimum.png");
        [self.keyAudition scrollRectToVisible:self.keyAudition.bounds];
        snapshot(self.root, @"key-sidebar-correction.png");
        check(NSIntersectsRect(self.keyAudition.frame, self.keyInspector.visibleRect),
              "correction and audition controls are reachable by scrolling at minimum size");
        std::cout << "Key workflow checks: " << count << ", failures: 0" << std::endl;
        std::exit(0);
    } catch (const std::exception &e) {
        std::cerr << "Key workflow failed after " << count << ": " << e.what() << std::endl;
        [self stop];
        std::exit(1);
    }
}
@end
