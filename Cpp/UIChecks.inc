// Compiled only by check-cpp-ui.sh. Exercises this application's own AppKit objects.
#include <fstream>
#include <iostream>

@implementation SKApp (UIChecks)
- (void)runUIChecks {
    int checks = 0;
    auto check = [&](bool condition, const char *name) {
        ++checks;
        if (!condition)
            throw std::runtime_error(name);
        std::cout << "PASS " << name << std::endl;
    };
    auto spin = [](double seconds) {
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
    auto key = [&](unsigned short code, bool repeat = false) {
        NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                      location:NSZeroPoint
                                 modifierFlags:0
                                     timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:self.window.windowNumber
                                       context:nil
                                    characters:@" "
                   charactersIgnoringModifiers:@" "
                                     isARepeat:repeat
                                       keyCode:code];
        [NSApp postEvent:e atStart:NO];
        spin(.06);
    };
    try {
        check(self.renderPath != nil, "isolated notes path required");
        editor.load(demo());
        self.fileName = @"C++ UI check";
        self.muted = YES;
        [self select:{48000, 480000}];
        [self.window makeKeyAndOrderFront:nil];
        [self.window makeFirstResponder:self.root.wave];
        check([NSApp.mainMenu itemWithTitle:@"工作流"].submenu.numberOfItems == 3, "workflow menu");
        [self command:@61];
        check(self.workflow.visible, "workflow window opens");
        [self.workflow close];
        [self.window makeKeyAndOrderFront:nil];
        [self.window makeFirstResponder:self.root.wave];
        key(49);
        spin(.4);
        check(self.playing && self.playhead > 56000 && scheduled > 48000 + 6144,
              "space starts and advances real player");
        for (int i = 0; i < 8; ++i)
            key(49, true);
        check(self.playing, "space autorepeat stays playing");
        key(49);
        check(!self.playing && !self.paused, "space stops once");
        [self command:@30];
        spin(.15);
        [self command:@35];
        Frame pausedAt = self.playhead;
        spin(.2);
        check(self.paused && !self.playing && self.playhead == pausedAt, "pause holds position");
        [self command:@35];
        spin(.2);
        check(self.playing && self.playhead > pausedAt, "pause resumes");
        [self stop];
        [self select:{1000, 1216}];
        self.loop = YES;
        [self command:@30];
        spin(.25);
        check(self.playing && self.playhead >= 1000 && self.playhead < 1216,
              "short selection loops");
        [self stop];
        self.loop = NO;
        [self select:{1000, 1001}];
        [self command:@30];
        spin(.25);
        check(!self.playing, "single-frame playback finishes");
        [self select:{96000, 144000}];
        Frame before = editor.state.audio.frames();
        [self command:@26];
        for (int i = 0; self.busy && i < 200; ++i)
            spin(.02);
        check(!self.busy && editor.state.audio.frames() == before - 48000 - 720,
              "UI delete applies overlap");
        [self command:@20];
        check(editor.state.audio.frames() == before, "UI undo restores frames");
        editor.adjustGain(4);
        [self flushGain];
        check(editor.pendingDB == 0 && editor.canUndo(), "gain commits from UI");
        [self command:@20];
        [self saveCopy];
        spin(.3);
        check(self.savePanel != nil && self.window.attachedSheet != nil,
              "native copy format sheet opens");
        [self.savePanel cancel:nil];
        spin(.3);
        check(!self.panelOpen && self.savePanel == nil, "copy cancel releases editor");
        [self showNotes];
        self.notesText.string = @"中文使用建议\n保留内容";
        check([self saveNotes], "notes save");
        [self.notesPanel close];
        [self showNotes];
        check([self.notesText.string containsString:@"保留内容"], "notes reopen preserves body");
        [self.notesPanel close];
        NSRect original = self.window.frame;
        [self.window maximize:nil];
        spin(.35);
        check(NSEqualRects(self.window.frame, self.window.screen.visibleFrame), "window maximizes");
        [self.window maximize:nil];
        spin(.35);
        check(NSEqualRects(self.window.frame, original), "window restores");
        self.window.contentView.frame = NSMakeRect(0, 0, 1120, 790);
        [self.root layoutSubtreeIfNeeded];
        check(NSMaxX(self.root.saveButtons.lastObject.frame) < NSMinX(self.root.notes.frame),
              "minimum width buttons do not overlap");
        [self.window setContentSize:NSMakeSize(1280, 820)];
        [self select:{96000, 264000}];
        [self.root layoutSubtreeIfNeeded];
        [self.root displayIfNeeded];
        NSBitmapImageRep *image =
            [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
        [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:image];
        check([[image representationUsingType:NSBitmapImageFileTypePNG
                                   properties:@{}] writeToFile:self.renderPath atomically:YES],
              "actual window snapshot");
        std::cout << "UI checks: " << checks << ", failures: 0" << std::endl;
        [self stop];
        std::exit(0);
    } catch (const std::exception &e) {
        std::cerr << "UI check failed after " << checks << ": " << e.what() << std::endl;
        [self stop];
        std::exit(1);
    }
}
@end
