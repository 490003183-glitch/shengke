// Focused notes/default-parameter checks; no playback, DSP matrix or full UI suite.
#include <iostream>
@implementation SKApp (NotesChecks)
- (void)runNotesChecks {
    int count = 0;
    auto check = [&](bool pass, const char *name) {
        if (!pass)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
    };
    auto pump = [] {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:[NSDate dateWithTimeIntervalSinceNow:.02]
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
        if (event)
            [NSApp sendEvent:event];
    };
    auto snapshot = [&](NSView *view, NSString *name) {
        [view layoutSubtreeIfNeeded];
        NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        return [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
            writeToFile:[[self.renderPath stringByDeletingLastPathComponent]
                            stringByAppendingPathComponent:name]
             atomically:YES];
    };
    NSPasteboard *board = [NSPasteboard pasteboardWithUniqueName];
    try {
        check(self.renderPath && notesStore, "notes use isolated local storage");
        auto revision = editor.state.audio.revision;
        [self showNotes];
        [self.notesText loadMarkdown:@"图片前\n图片后 · **文字原样保留**"];
        self.notesText.selectedRange = NSMakeRange(4, 0);
        NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(240, 80)];
        [image lockFocus];
        [mint() setFill];
        NSRectFill(NSMakeRect(0, 0, 240, 80));
        label(@"粘贴图片 · 保存在本机", NSMakePoint(16, 30), 16, NSColor.blackColor);
        [image unlockFocus];
        NSData *png = [[NSBitmapImageRep imageRepWithData:image.TIFFRepresentation]
            representationUsingType:NSBitmapImageFileTypePNG
                         properties:@{}];
        [board setData:png forType:NSPasteboardTypePNG];
        check([self.notesText pasteFromBoard:board], "PNG pastes at the notes caret");
        NSString *body = [self.notesText markdown];
        check([body containsString:@"![图片](使用建议附件/"] && [body hasPrefix:@"图片前\n"] &&
                  [body hasSuffix:@"图片后 · **文字原样保留**"] && notesStore->body == str(body),
              "image link and surrounding text autosave to Markdown");
        NSArray<NSURL *> *files =
            [NSFileManager.defaultManager contentsOfDirectoryAtURL:self.notesText.assetsDirectory
                                        includingPropertiesForKeys:nil
                                                           options:0
                                                             error:nil];
        check(files.count == 1 && [[NSData dataWithContentsOfURL:files.firstObject] isEqual:png],
              "local attachment keeps the clipboard PNG bytes");
        [self.notesText.undoManager undo];
        check(![[self.notesText markdown] containsString:@"![图片]"], "pasted image can be undone");
        [self.notesText.undoManager redo];
        check([[self.notesText markdown] isEqualToString:body], "redo restores the saved image");
        [self command:@71];
        auto path = notesStore->path;
        [self.notesOverlay removeFromSuperview];
        self.notesOverlay = nil;
        self.notesText = nil;
        notesStore = std::make_unique<Notes>(path, "focused-upgrade");
        [self showNotes];
        __block int attachments = 0;
        [self.notesText.textStorage
            enumerateAttribute:NSAttachmentAttributeName
                       inRange:NSMakeRange(0, self.notesText.textStorage.length)
                       options:0
                    usingBlock:^(id value, NSRange, BOOL *) {
                        attachments += value != nil;
                    }];
        check(attachments == 1 && [[self.notesText markdown] isEqualToString:body],
              "fresh store and editor restore image and text across version changes");
        NSString *missing = @"缺图仍保留引用：![图片](使用建议附件/missing.png)";
        [self.notesText loadMarkdown:missing];
        check([[self.notesText markdown] isEqualToString:missing],
              "missing attachments retain their Markdown instead of deleting text");
        [self.notesText loadMarkdown:body];
        self.notesText.selectedRange = NSMakeRange(self.notesText.string.length, 0);
        [board clearContents];
        [board setData:image.TIFFRepresentation forType:NSPasteboardTypeTIFF];
        check([self.notesText pasteFromBoard:board], "TIFF clipboard image persists as PNG");
        [board clearContents];
        [board writeObjects:@[ files.firstObject ]];
        check([self.notesText pasteFromBoard:board], "copied image file pastes into notes");
        [board clearContents];
        [board setString:@"\n追加中文建议" forType:NSPasteboardTypeString];
        check([self.notesText pasteFromBoard:board] &&
                  [[self.notesText markdown] hasSuffix:@"追加中文建议"],
              "plain-text paste still works after images");
        check(snapshot(self.notesOverlay, @"notes-images.png"), "notes image rendering snapshot");
        check(editor.state.audio.revision == revision && !self.playing,
              "notes editing leaves audio unchanged and does not start playback");
        [self command:@71];
        [self showKeyAnalysis];
        check(self.keyWindowField.doubleValue == 15 && self.keyMinimumField.doubleValue == 15,
              "both initial Key controls default to 15 seconds");
        auto waitKey = [&] {
            NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:20];
            while (self.analysingKeys && deadline.timeIntervalSinceNow > 0)
                pump();
            if (self.analysingKeys)
                throw std::runtime_error("Key worker timeout");
        };
        waitKey();
        check(editor.state.audio.keys.analysed &&
                  editor.state.audio.keys.parameters.minimumSeconds == 15,
              "first analysis actually applies the 15 second minimum");
        snapshot(self.keyInspector, @"key-defaults-15s.png");
        [self.window makeFirstResponder:nil];
        self.keyWindowField.stringValue = @"12";
        self.keyMinimumField.stringValue = @"7";
        [self applyKeyAnalysis:nil];
        waitKey();
        self.root.tabs.selectedSegment = 0;
        [self tabChanged:nil];
        [self showKeyAnalysis];
        check(self.keyWindowField.doubleValue == 12 && self.keyMinimumField.doubleValue == 7,
              "reopening preserves explicitly applied parameters");
        std::cout << "Notes/default checks: " << count << ", failures: 0" << std::endl;
        [board releaseGlobally];
        std::exit(0);
    } catch (const std::exception &e) {
        std::cerr << "Notes/default check failed: " << e.what() << std::endl;
        [board releaseGlobally];
        std::exit(1);
    }
}
@end
