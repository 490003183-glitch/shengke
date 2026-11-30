// Focused file entry, cancellation and read-only-source save checks.
#include <iostream>
@implementation SKApp (ImportUIChecks)
- (void)runImportUIChecks {
    int count = 0;
    auto check = [&](bool ok, const char *name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
    };
    auto pump = [](double seconds) {
        NSDate *until = [NSDate dateWithTimeIntervalSinceNow:seconds];
        while (until.timeIntervalSinceNow > 0) {
            NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
            if (e)
                [NSApp sendEvent:e];
        }
    };
    auto wait = [&] {
        for (int i = 0; self.busy && i < 1500; ++i)
            pump(.02);
        check(!self.busy, "import or save worker finishes");
    };
    auto snapshot = [&](NSString *name) {
        [self.root layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
        [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:rep];
        check([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[self.renderPath.stringByDeletingLastPathComponent
                                  stringByAppendingPathComponent:name]
                   atomically:YES],
              "focused UI snapshot saved");
    };
    @try {
        try {
            check(self.renderPath != nil, "test preferences and notes isolated");
            self.muted = YES;
            NSArray *args = NSProcessInfo.processInfo.arguments;
            NSUInteger at = [args indexOfObject:@"--import-fixtures"];
            check(at != NSNotFound && at + 1 < args.count, "explicit fixture directory");
            auto fixtures = std::filesystem::path(str(args[at + 1]));
            auto root =
                std::filesystem::path(str(self.renderPath.stringByDeletingLastPathComponent));
            auto url = [&](const std::filesystem::path &p) {
                return [NSURL fileURLWithPath:ns(p.string())];
            };
            [self loadURL:url(fixtures / "tone.qmc0")];
            check(self.importing && !self.root.busyOverlay.cancelImport.hidden &&
                      !self.root.busyOverlay.importBar.hidden,
                  "inline progress and cancel shown during import");
            snapshot(@"import-progress.png");
            wait();
            check(!self.window.attachedSheet && source && source->encoding.extension() == "mp3" &&
                      !source->canOverwrite(),
                  "QMC imported with MP3 codec and protected source");
            check(!self.root.saveButtons[0].enabled && self.root.saveButtons[1].enabled &&
                      self.root.saveButtons[2].enabled,
                  "only overwrite disabled; existing copy and WAV buttons remain available");
            check([self.root.formatLabel.stringValue containsString:@"QMC"],
                  "header shows encrypted source and internal codec");
            snapshot(@"import-open.png");
            [self command:@15];
            pump(.2);
            check(self.savePanel &&
                      [self.savePanel.nameFieldStringValue.pathExtension isEqualToString:@"mp3"] &&
                      [self.formatPicker.titleOfSelectedItem containsString:@"内部原编码"],
                  "Cmd-S command opens copy with internal MP3 default");
            [self.savePanel cancel:nil];
            pump(.2);
            auto oldRevision = editor.state.audio.revision;
            auto oldPath = source->path;
            [self loadURL:url(fixtures / "tone.qmc0")];
            [self.root.busyOverlay.cancelImport performClick:nil];
            wait();
            check(editor.state.audio.revision == oldRevision && source->path == oldPath &&
                      [self.status containsString:@"取消"],
                  "cancel button preserves current document and source");
            [self loadURL:url(fixtures / "broken.ncm")];
            wait();
            pump(.1);
            check(editor.state.audio.revision == oldRevision && source->path == oldPath &&
                      self.window.attachedSheet,
                  "failed import reports error and preserves current document");
            [self.window endSheet:self.window.attachedSheet returnCode:NSModalResponseCancel];
            pump(.2);
            auto originalCache = source->importFiles->directory;
            [self application:NSApp openURLs:@[ url(fixtures / "plain.ncm") ]];
            wait();
            check(!std::filesystem::exists(originalCache) && source->encoding.extension() == "flac",
                  "Finder/Dock openURLs replaces source and clears previous cache");
            [self acceptDrop:url(fixtures / "tone.mgg")];
            wait();
            check(source->encoding.container == oggContainer &&
                      editor.state.audio.frames() == 144000,
                  "window drop imports full Vorbis audio");
            [self command:@15];
            pump(.2);
            check(self.savePanel &&
                      [self.savePanel.nameFieldStringValue.pathExtension isEqualToString:@"wav"],
                  "Vorbis defaults to writable WAV copy");
            [self.savePanel cancel:nil];
            pump(.2);
            check(!self.panelOpen && !self.savePanel,
                  "cancel copy returns to imported audio without writing source");
            [self playFrom:0 range:{0, 48000} document:editor.state.audio preview:NO];
            pump(.2);
            check(self.playing && self.engine.isRunning,
                  "imported audio enters existing playback engine");
            [self stop];
            auto input = root / ("sk-import-test-" + str(NSUUID.UUID.UUIDString) + ".ncm");
            std::filesystem::copy_file(fixtures / "plain.ncm", input);
            [self loadURL:url(input)];
            wait();
            auto collision = input;
            collision.replace_extension("wav");
            writeAudio(editor.state.audio, collision, Encoding::pcm(editor.state.audio.rate, 2));
            auto expected = input.parent_path() / (input.stem().string() + "-转换.wav");
            [self command:@14];
            wait();
            pump(.1);
            check(!self.window.attachedSheet && source->path == expected &&
                      !std::filesystem::exists(input) && std::filesystem::exists(collision),
                  "WAV conversion avoids collision before trashing only the test encrypted source");
            check(readAudio(expected).frames() == editor.state.audio.frames() &&
                      source->canOverwrite(),
                  "converted ordinary WAV can use normal overwrite");
            [self loadURL:url(fixtures / "tone.qmc0")];
            wait();
            auto cache = source->importFiles->directory;
            [self clearCurrentFile];
            check(!std::filesystem::exists(cache) && !source,
                  "close-document cleans imported payload");
            std::cout << "IMPORT UI CHECKS PASSED: " << count << std::endl;
            self.allowQuit = YES;
            [NSApp terminate:nil];
        } catch (const std::exception &e) {
            std::cerr << "IMPORT UI FAIL after " << count << ": " << e.what() << std::endl;
            std::exit(1);
        }
    } @catch (NSException *exception) {
        std::cerr << "IMPORT UI EXCEPTION: " << str(exception.reason) << std::endl;
        std::exit(1);
    }
}
@end
