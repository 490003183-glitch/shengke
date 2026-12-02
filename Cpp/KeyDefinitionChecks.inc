#include "KeyFixtures.hpp"

@implementation SKApp (KeyDefinitionChecks)
- (void)runKeySplitChecks {
    auto check = [](bool ok, const char *label) {
        if (!ok)
            throw std::runtime_error(label);
        std::cout << "PASS " << label << std::endl;
    };
    auto open = [&](Frame at, bool control = false) {
        [self.root layoutSubtreeIfNeeded];
        auto lane = self.root.keyLane;
        NSPoint p = [lane convertPoint:NSMakePoint([self.root.wave xAt:at], 16) toView:nil];
        auto event = [NSEvent mouseEventWithType:control ? NSEventTypeLeftMouseDown : NSEventTypeRightMouseDown
                                        location:p modifierFlags:control ? NSEventModifierFlagControl : 0
                                       timestamp:0 windowNumber:self.window.windowNumber context:nil
                                     eventNumber:1 clickCount:1 pressure:1];
        if (control)
            [lane mouseDown:event];
        else
            [lane rightMouseDown:event];
        for (NSView *v in self.keyTargetPopover.contentViewController.view.subviews)
            if ([v isKindOfClass:NSButton.class] &&
                ((NSButton *)v).action == @selector(splitSelectedKeyRegion:))
                return (NSButton *)v;
        return (NSButton *)nil;
    };
    try {
        check(self.renderPath != nil, "isolated document and preferences");
        self.muted = YES;
        self.follow = NO;
        [self stop];
        auto song = keyFixture({0, false}, 48000, 2, 6);
        Frame end = song.frames(), cut = end / 2;
        song.keys.analysed = true;
        song.keys.regions = {{{0, end}, {0, false}, .2, false, 100, KeyTarget{-1, 2}}};
        editor.load(song);
        [self showKeyAnalysis];
        auto edge = open(0);
        check(self.keyTargetPopover.shown && edge && !edge.enabled && !editor.canUndo(),
              "existing endpoint cannot create an empty block");
        [self.keyTargetPopover close];
        editor.viewStart = cut / 2;
        editor.viewLength = cut;
        [self playFrom:cut / 2 range:{0, end} document:song preview:NO];
        auto session = generation;
        auto split = open(cut, true);
        check(self.keyTargetPopover.shown && split.enabled && split.tag == cut,
              "Control-click on zoomed and panned lane captures the mouse frame");
        // The playback cursor and viewport need not remain where they were when the menu opened.
        editor.viewStart += cut / 10;
        [split performClick:nil];
        const auto &regions = editor.state.audio.keys.regions;
        check(regions.size() == 2 && regions[0].range.begin == 0 && regions[0].range.end == cut &&
                  regions[1].range.begin == cut && regions[1].range.end == end &&
                  regions[0].id == 100 && regions[1].id != 100 && regions[1].id == selectedKeyID &&
                  editor.state.selection.begin == cut && editor.state.selection.end == end,
              "split at captured frame selects independent right half");
        check(self.playing && generation == session, "right-click and split keep the same playback session");
        check(regions[1].key == regions[0].key && !regions[1].confirmed && !regions[0].confirmed &&
                  regions[1].confidence == .2 && regions[1].target->semitones == 2 &&
                  regions[0].target->semitones == 2 && pendingKeyPlan(editor.state.audio).size() == 1 &&
                  editor.state.audio.pieces[0].asset == song.pieces[0].asset,
              "split preserves confidence, samples and continuous inherited transposition");
        auto rightID = regions[1].id;
        [self command:@20];
        check(editor.state.audio.keys.regions.size() == 1 && selectedKeyID == 100 && !editor.canUndo(),
              "one undo restores original block and inspector");
        [self command:@21];
        check(editor.state.audio.keys.regions.size() == 2 && selectedKeyID == rightID,
              "one redo restores the same two blocks and selected right half");
        editor.fit();
        [self playFrom:cut / 2 range:{0, end} document:editor.state.audio preview:NO];
        auto again = open(cut + cut / 2);
        check(again.enabled, "either resulting block can be split again");
        [self.keyCurrentField.window makeFirstResponder:nil];
        self.keyCurrentField.stringValue = @"1=F";
        [self.keyCurrentConfirm performClick:nil];
        session = generation;
        [self command:@35];
        self.keySemitoneField.stringValue = @"-3";
        [self.keyTargetSet performClick:nil];
        auto plan = pendingKeyPlan(editor.state.audio);
        check(self.paused && !self.playing && generation != session &&
                  pendingKeyPlan(playback).size() == 2,
              "changing one target updates the audition while preserving pause");
        check(plan.size() == 2 && plan[0].range.end == cut && plan[0].semitones == 2 &&
                  plan[1].range.begin == cut && plan[1].semitones == -3 &&
                  editor.state.audio.keys.regions[0].key.tonic == 0 &&
                  editor.state.audio.keys.regions[1].key.tonic == 5,
              "correcting and targeting the right block leaves the left settings untouched");
        [self.root.keyExecute performClick:nil];
        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:15];
        while (self.busy && deadline.timeIntervalSinceNow > 0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
        check(!self.busy && pendingKeyPlan(editor.state.audio).empty() &&
                  editor.state.audio.frames() == end && editor.state.audio.keys.regions.size() == 2 &&
                  editor.state.audio.keys.regions[0].key.tonic == 2 &&
                  editor.state.audio.keys.regions[1].key.tonic == 2 &&
                  editor.state.audio.keys.regions[1].range.begin == cut,
              "executing different shifts keeps both blocks even when resulting Keys match");
        [self command:@20];
        check(pendingKeyPlan(editor.state.audio).size() == 2 &&
                  editor.state.audio.samples({0, end}) == song.samples({0, end}),
              "undoing execution restores both staged settings and original samples");
        auto noTarget = song;
        noTarget.keys.regions.front().target.reset();
        auto part = splitKeyRegion(noTarget, 100, cut);
        splitKeyRegion(noTarget, part.id, cut + cut / 2);
        auto fresh = song.keys;
        fresh.regions = {{{0, end}, {9, true}, .6, false, 200}};
        auto updated = preserveConfirmed(fresh, noTarget.keys, end);
        check(updated.regions.size() == 3 && updated.regions[1].range.begin == cut &&
                  updated.regions[2].range.begin == cut + cut / 2 &&
                  std::all_of(updated.regions.begin(), updated.regions.end(), [](const auto &r) {
                      return r.key == MusicalKey{9, true} && !r.confirmed && !r.target;
                  }), "reanalysis keeps repeated manual cuts and updates unconfirmed pitches");
        deleteKeyRegion(noTarget, part.id);
        auto withGap = preserveConfirmed(fresh, noTarget.keys, end);
        check(withGap.regions.size() == 2 && withGap.regions[0].range.end == cut &&
                  withGap.regions[1].range.begin == cut + cut / 2 && withGap.excluded.size() == 1,
              "deleting one split block keeps its exclusion on reanalysis");
        std::cout << "KEY SPLIT CHECKS PASSED" << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "KEY SPLIT FAIL: " << e.what() << std::endl;
        std::exit(1);
    }
}
- (void)runKeyDefinitionChecks {
    int count = 0;
    auto check = [&](bool ok, const char *label) {
        if (!ok)
            throw std::runtime_error(label);
        std::cout << "PASS " << ++count << " " << label << std::endl;
    };
    auto pump = [] {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
        if (event)
            [NSApp sendEvent:event];
    };
    auto wait = [&] {
        for (int i = 0; i < 4000 && self.keyCreationBusy; ++i)
            pump();
        check(!self.keyCreationBusy, "background QM prefill completes");
    };
    auto right = [&](Frame at) {
        [self.root layoutSubtreeIfNeeded];
        NSPoint p =
            [self.root.keyLane convertPoint:NSMakePoint([self.root.wave xAt:at], 16) toView:nil];
        NSEvent *event = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown
                                            location:p
                                       modifierFlags:0
                                           timestamp:0
                                        windowNumber:self.window.windowNumber
                                             context:nil
                                         eventNumber:1
                                          clickCount:1
                                            pressure:1];
        [self.root.keyLane rightMouseDown:event];
    };
    auto snapshot = [&](NSView *view, NSString *name) {
        [view layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                  stringByAppendingPathComponent:name]
                   atomically:YES],
              "native popover screenshot");
    };
    auto text = [&](NSTextField *field, NSString *value) {
        [field.window makeFirstResponder:nil];
        field.stringValue = value;
    };
    try {
        check(self.renderPath != nil, "isolated preferences and notes");
        self.muted = YES;
        [self stop];
        auto first = keyFixture({0, false}, 44100, 1, 20);
        auto second = keyFixture({5, false}, 44100, 1, 20);
        auto samples = first.samples({0, first.frames()});
        auto tail = second.samples({0, second.frames()});
        samples.insert(samples.end(), tail.begin(), tail.end());
        auto original = Document::from(44100, 1, samples);
        original.keys.analysed = true;
        editor.load(original);
        [self refresh];
        right(0);
        check(self.keyCreatePopover.shown && self.keyCreationBusy && !self.keyCreateButton.enabled,
              "blank right-click automatically starts QM and prevents premature creation");
        check(keyCreationAnalysisRange.begin == 0 && keyCreationAnalysisRange.end == 20 * 44100 &&
                  keyCreationGap.end == original.frames(),
              "analysis uses only next twenty seconds while block range remains whole gap");
        [self createSelectedKeyRegion:nil];
        check(editor.state.audio.keys.regions.empty() && !editor.canUndo(),
              "analysis does not create or edit audio");
        wait();
        check(keyCreationDetected == MusicalKey{0, false} &&
                  [self.keyCreateValue.stringValue isEqualToString:@"1=C"],
              "actual QM result from first cadence is automatically filled");
        check(self.keyCreateButton.enabled && !self.analysingKeys &&
                  self.keyCreateIndicator.doubleValue == 100,
              "prefill finishes without launching whole-song recognition");
        snapshot(self.keyCreatePopover.contentViewController.view, @"key-auto-prefill.png");
        [self.keyCreateButton performClick:nil];
        check(editor.state.audio.keys.regions.size() == 1 &&
                  editor.state.audio.keys.regions[0].confirmed &&
                  !editor.state.audio.keys.regions[0].target &&
                  editor.state.audio.samples({0, original.frames()}) == samples,
              "prefilled definition creates confirmed metadata without a target or sample change");
        [self command:@20];
        check(editor.state.audio.keys.regions.empty(), "prefilled creation is one undo");
        [self command:@21];
        check(editor.state.audio.keys.regions.size() == 1, "prefilled creation is one redo");

        editor.load(original);
        [self refresh];
        right(8 * 44100);
        auto cancel = keyCreationCancellation;
        uint64_t token = keyCreationGeneration;
        check(keyCreationAnalysisRange.begin == 8 * 44100 &&
                  keyCreationAnalysisRange.end == 28 * 44100,
              "reference window follows actual clicked position");
        [self.keyCreatePopover close];
        for (int i = 0; i < 10; ++i)
            pump();
        check(cancel->load() && !self.keyCreationBusy && keyCreationGeneration != token &&
                  !editor.canUndo(),
              "closing prefill cancels worker and leaves no edit");

        auto bounded = original;
        bounded.keys.regions = {{{12 * 44100, original.frames()}, {5, false}, 1, true, 88, {}}};
        editor.load(bounded);
        [self refresh];
        right(10 * 44100);
        check(keyCreationAnalysisRange.begin == 10 * 44100 &&
                  keyCreationAnalysisRange.end == 12 * 44100,
              "analysis stops at next existing Key block");
        [self.keyCreatePopover close];
        editor.load(original);
        [self refresh];
        right(original.frames() - 44100);
        check(keyCreationAnalysisRange.end == original.frames() &&
                  keyCreationAnalysisRange.size() == 44100,
              "short file tail is analysed without reading past end");
        wait();
        [self.keyCreatePopover close];
        right(0);
        token = keyCreationGeneration;
        editor.load(first);
        [self refresh];
        for (int i = 0; i < 10; ++i)
            pump();
        check(!self.keyCreatePopover.shown && !self.keyCreationBusy &&
                  keyCreationGeneration != token,
              "document change cancels prefill and discards old result");

        auto silent = Document::from(44100, 1, std::vector<float>(44100, 0));
        silent.keys.analysed = true;
        editor.load(silent);
        [self refresh];
        right(0);
        wait();
        check(!keyCreationDetected.known() && self.keyCreateValue.stringValue.length == 0 &&
                  [self.keyCreateStatus.stringValue containsString:@"未识别"],
              "silence reports unknown instead of fabricating a Key");
        text(self.keyCreateValue, @"1=F");
        [self createSelectedKeyRegion:nil];
        check(numberedKey(editor.state.audio.keys.regions[0].key) == "1=F",
              "unknown result permits manual fallback");

        auto keyed = original;
        keyed.keys.regions = {
            {{0, 20 * 44100}, {7, false}, .2, false, 100, KeyTarget{2, 0}},
            {{25 * 44100, original.frames()}, {9, true}, 1, true, 101, KeyTarget{2, 0}}};
        keyed.keys.excluded = {{20 * 44100, 25 * 44100}};
        editor.load(keyed);
        defaultTargetDo = 5;
        [self refresh];
        right(10 * 44100);
        check(self.keyTargetPopover.shown &&
                  [self.keyCurrentField.stringValue isEqualToString:@"1=G"] &&
                  [self.keyTargetField.stringValue isEqualToString:@"1=D"],
              "context popover separates original Key from transpose target");
        snapshot(self.keyTargetPopover.contentViewController.view, @"key-correction.png");
        text(self.keyCurrentField, @"1=A");
        [self controlTextDidChange:[NSNotification
                                       notificationWithName:NSControlTextDidChangeNotification
                                                     object:self.keyCurrentField]];
        check(!self.keyTargetSet.enabled,
              "unconfirmed source change cannot set a misleading target");
        [self setSelectedKeyTarget:nil];
        check(!editor.canUndo() && editor.state.audio.keys.regions[0].key.tonic == 7,
              "target action does not silently apply source correction");
        [self.keyCurrentConfirm performClick:nil];
        auto region = editor.state.audio.keys.regions[0];
        check(region.key == MusicalKey{9, false} && region.confirmed && region.id == 100 &&
                  region.range.end == 20 * 44100 && region.target->numberedTonic == 2,
              "confirm correction updates only source Key and preserves region and target");
        auto plan = pendingKeyPlan(editor.state.audio);
        check(plan.size() == 2 && plan[0].semitones == 5 && defaultTargetDo == 5 &&
                  [self.keyTargetSummary.stringValue containsString:@"+5.00"],
              "existing target recalculates semitones without replacing saved default");
        check(editor.state.audio.samples({0, original.frames()}) == samples &&
                  editor.state.audio.keys.excluded.size() == 1 &&
                  editor.state.audio.keys.regions[1].key == MusicalKey{9, true},
              "correction preserves samples, exclusions and other blocks");
        [self.keyTargetPopover close];
        [self command:@20];
        check(editor.state.audio.keys.regions[0].key.tonic == 7 &&
                  !editor.state.audio.keys.regions[0].confirmed,
              "source correction is one undo");
        [self command:@21];
        check(editor.state.audio.keys.regions[0].key.tonic == 9, "source correction is one redo");
        right(30 * 44100);
        text(self.keyCurrentField, @"1=F");
        [self correctPopoverKey:nil];
        region = editor.state.audio.keys.regions[1];
        check(region.key == MusicalKey{2, true} && numberedKey(region.key) == "1=F" &&
                  targetShift(region.key, *region.target) == -3,
              "numbered correction preserves minor mode with the proper relative major");
        text(self.keyCurrentField, @"invalid");
        [self correctPopoverKey:nil];
        check(editor.state.audio.keys.regions[1].key == MusicalKey{2, true},
              "invalid correction leaves current Key unchanged");
        text(self.keyCurrentField, @"1=C");
        [self.keyTargetPopover close];
        check(editor.state.audio.keys.regions[1].key == MusicalKey{2, true},
              "dismissing an unconfirmed correction leaves it unchanged");
        right(30 * 44100);
        text(self.keyCurrentField, @"C major");
        [self correctPopoverKey:nil];
        check(editor.state.audio.keys.regions[1].key == MusicalKey{0, false},
              "explicit complete Key can correct the detected mode");
        [self.keyTargetPopover close];
        check(!keyDefinitionChanged("1=?", {}) && targetShift({}, KeyTarget{-1, 2}) == 2,
              "unchanged unknown Key retains explicit semitone workflow");
        std::cout << "KEY DEFINITION CHECKS PASSED: " << count << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "KEY DEFINITION FAIL after " << count << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
- (void)runKeyTargetControlChecks {
    int count = 0;
    auto check = [&](bool ok, const char *label) {
        if (!ok)
            throw std::runtime_error(label);
        std::cout << "PASS " << ++count << " " << label << std::endl;
    };
    auto edit = [&](NSTextField *field, NSString *value) {
        [field.window makeFirstResponder:field];
        field.currentEditor.string = value;
        [(id<NSControlTextEditingDelegate>)self
            controlTextDidChange:[NSNotification
                                     notificationWithName:NSControlTextDidChangeNotification
                                                   object:field]];
    };
    auto open = [&] { [self showKeyTarget:100 at:NSMakeRect(250, 0, 100, 30)]; };
    auto shift = [&] { return [self keyTargetDraft].semitones; };
    try {
        check(self.renderPath != nil, "isolated preferences and notes");
        self.muted = YES;
        [self stop];
        auto original = Document::from(48000, 1, std::vector<float>(48000, .1f));
        original.keys.analysed = true;
        original.keys.regions = {{{0, 48000}, {7, false}, 1, true, 100, KeyTarget{2, 0}}};
        editor.load(original);
        defaultTargetDo = 5;
        [self refresh];
        open();
        check(self.keyTargetPopover.shown && self.keySemitoneField.doubleValue == -5,
              "G to D prefills minus five semitones");
        [self.keySemitoneDown performClick:nil];
        check(shift() == -6 && [self.keyTargetField.stringValue isEqualToString:@"1=Db"],
              "minus button synchronizes target note and numeric shift");
        [self.keySemitoneUp performClick:nil];
        check(shift() == -5 && [self.keyTargetField.stringValue isEqualToString:@"1=D"] &&
                  !editor.canUndo() &&
                  editor.state.audio.keys.regions[0].target->numberedTonic == 2,
              "plus button changes draft only, leaving staged plan and history unchanged");
        [self.keyTargetPopover close];
        open();
        check(!self.keyTargetUsesSemitones && self.keySemitoneField.doubleValue == -5,
              "closing discards an unconfirmed stepped draft");
        edit(self.keySemitoneField, @"+14");
        check(shift() == 14 && [self.keyTargetField.stringValue isEqualToString:@"1=A"],
              "live numeric edit preserves octave and derives target note before Return");
        [self.keyTargetSet performClick:nil];
        check(editor.state.audio.keys.regions[0].target->numberedTonic == -1 &&
                  pendingKeyPlan(editor.state.audio)[0].semitones == 14 && defaultTargetDo == 5 &&
                  editor.state.audio.samples({0, 48000}) == original.samples({0, 48000}),
              "setting numeric target stages exact shift, preserves default and leaves samples "
              "alone");
        [self command:@20];
        check(editor.state.audio.keys.regions[0].target->numberedTonic == 2,
              "target assignment is one undo");
        [self command:@21];
        open();
        check(self.keyTargetUsesSemitones && shift() == 14 &&
                  [self.keyTargetField.stringValue isEqualToString:@"1=A"],
              "redo and reopen retain plus fourteen, not plus two");
        edit(self.keyTargetField, @"1=E");
        check(!self.keyTargetUsesSemitones && self.keySemitoneField.doubleValue == -3,
              "typing a numbered target switches back to target-note mode");
        [self.keyTargetSet performClick:nil];
        check(defaultTargetDo == 4 && editor.state.audio.keys.regions[0].target->numberedTonic == 4,
              "explicit numbered target is stored as remembered default");
        open();
        edit(self.keySemitoneField, @"+24");
        check(!self.keySemitoneUp.enabled && self.keySemitoneDown.enabled && shift() == 24,
              "upper bound disables plus");
        edit(self.keySemitoneField, @"−24");
        check(!self.keySemitoneDown.enabled && self.keySemitoneUp.enabled && shift() == -24,
              "Unicode minus accepted and lower bound disables minus");
        edit(self.keySemitoneField, @"+2.5");
        [self.keySemitoneUp performClick:nil];
        check(shift() == 3.5 && [self.keyTargetField.stringValue isEqualToString:@"+3.5"],
              "fractional shifts remain numeric and buttons add one semitone");
        edit(self.keySemitoneField, @"25");
        check(!self.keyTargetSet.enabled && !self.keySemitoneDown.enabled &&
                  !self.keySemitoneUp.enabled,
              "invalid numeric entry blocks stale target submission");
        edit(self.keySemitoneField, @"+2");
        edit(self.keyCurrentField, @"1=A");
        check(!self.keyTargetSet.enabled && !self.keySemitoneUp.enabled,
              "unconfirmed current Key blocks stepper and target assignment");
        [self.keyCurrentConfirm performClick:nil];
        check(shift() == 2 && [self.keyTargetField.stringValue isEqualToString:@"1=B"],
              "confirmed source correction keeps numeric shift and updates destination");
        [self.keyTargetPopover close];
        original.keys.regions[0].key = {9, true};
        original.keys.regions[0].target.reset();
        editor.load(original);
        defaultTargetDo = -1;
        [self refresh];
        open();
        [self.keySemitoneUp performClick:nil];
        check(shift() == 1 && [self.keyTargetField.stringValue isEqualToString:@"1=Db"] &&
                  editor.state.audio.keys.regions[0].key == MusicalKey{9, true},
              "empty target steps from zero and minor uses relative-major numbered notation");
        NSView *view = self.keyTargetPopover.contentViewController.view;
        [view layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                  stringByAppendingPathComponent:@"key-target-controls.png"]
                   atomically:YES],
              "native target control screenshot");
        [self.keyTargetPopover close];
        original.keys.regions[0].key = {};
        editor.load(original);
        [self refresh];
        open();
        [self.keySemitoneDown performClick:nil];
        check(shift() == -1 && [self.keyTargetField.stringValue isEqualToString:@"-1"],
              "unknown source can use exact semitones without inventing a Key");
        [self.keyTargetPopover close];
        std::cout << "KEY TARGET CONTROL CHECKS PASSED: " << count << std::endl;
        self.allowQuit = YES;
        [NSApp terminate:nil];
    } catch (const std::exception &e) {
        std::cerr << "KEY TARGET CONTROL FAIL after " << count << ": " << e.what() << std::endl;
        std::exit(1);
    }
}
@end
