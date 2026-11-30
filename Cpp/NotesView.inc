// Images are local attachments; Markdown remains the durable, readable notes format.
static NSAttributedStringKey const noteImageMarkdown = @"SKNotesImageMarkdown";
@implementation SKNotesView
- (NSAttributedString *)imageText:(NSImage *)image markdown:(NSString *)markdown {
    NSImage *preview = [image copy];
    double width = std::max(1., image.size.width), height = std::max(1., image.size.height);
    double scale = std::min({1., 520. / width, 260. / height});
    preview.size = NSMakeSize(width * scale, height * scale);
    NSTextAttachment *attachment = [[NSTextAttachment alloc] initWithFileWrapper:nil];
    attachment.attachmentCell = [[NSTextAttachmentCell alloc] initImageCell:preview];
    NSMutableAttributedString *text =
        [[NSAttributedString attributedStringWithAttachment:attachment] mutableCopy];
    [text addAttribute:noteImageMarkdown value:markdown range:NSMakeRange(0, text.length)];
    return text;
}
- (void)loadMarkdown:(NSString *)markdown {
    NSMutableAttributedString *text =
        [[NSMutableAttributedString alloc] initWithString:markdown
                                               attributes:textAttributes(14, NSColor.textColor)];
    // Only resolve our own local attachments. Imported or remote links remain literal text.
    NSRegularExpression *pattern = [NSRegularExpression
        regularExpressionWithPattern:@"!\\[[^\\]\\n]*\\]\\((使用建议附件/[A-Za-z0-9-]+\\.png)\\)"
                             options:0
                               error:nil];
    NSArray<NSTextCheckingResult *> *matches =
        [pattern matchesInString:markdown options:0 range:NSMakeRange(0, markdown.length)];
    for (NSTextCheckingResult *match in matches.reverseObjectEnumerator) {
        NSString *relative = [markdown substringWithRange:[match rangeAtIndex:1]];
        NSURL *url = [self.assetsDirectory URLByAppendingPathComponent:relative.lastPathComponent];
        NSImage *image = [[NSImage alloc] initWithContentsOfURL:url];
        if (image.isValid)
            [text replaceCharactersInRange:match.range
                      withAttributedString:[self imageText:image
                                                  markdown:[markdown
                                                               substringWithRange:match.range]]];
    }
    [self.textStorage setAttributedString:text];
    self.typingAttributes = textAttributes(14, NSColor.textColor);
    [self.undoManager removeAllActions];
}
- (NSString *)markdown {
    NSMutableString *result = [NSMutableString new];
    NSAttributedString *text = self.textStorage;
    [text enumerateAttribute:NSAttachmentAttributeName
                     inRange:NSMakeRange(0, text.length)
                     options:0
                  usingBlock:^(id attachment, NSRange range, BOOL *) {
                      NSString *link = attachment ? [text attribute:noteImageMarkdown
                                                               atIndex:range.location
                                                        effectiveRange:nil]
                                                  : nil;
                      if (link)
                          [result appendString:link];
                      else
                          [result appendString:[text.string substringWithRange:range]];
                  }];
    return result;
}
- (BOOL)pasteFromBoard:(NSPasteboard *)board {
    NSImage *image = [[NSImage alloc] initWithPasteboard:board];
    if (!image.isValid) {
        NSArray<NSURL *> *urls =
            [board readObjectsForClasses:@[ NSURL.class ]
                                 options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
        if (urls.count)
            image = [[NSImage alloc] initWithContentsOfURL:urls.firstObject];
    }
    if (image.isValid) {
        NSData *png = [board dataForType:NSPasteboardTypePNG];
        if (!png) {
            NSBitmapImageRep *bitmap = [NSBitmapImageRep imageRepWithData:image.TIFFRepresentation];
            png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        }
        NSError *error = nil;
        if (!png.length || !self.assetsDirectory ||
            ![NSFileManager.defaultManager createDirectoryAtURL:self.assetsDirectory
                                    withIntermediateDirectories:YES
                                                     attributes:nil
                                                          error:&error]) {
            self.owner.notesStatus.stringValue =
                error.localizedDescription ?: @"无法保存粘贴的图片。";
            return NO;
        }
        NSString *name = [NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"png"];
        NSURL *url = [self.assetsDirectory URLByAppendingPathComponent:name];
        if (![png writeToURL:url options:NSDataWritingAtomic error:&error]) {
            self.owner.notesStatus.stringValue = error.localizedDescription;
            return NO;
        }
        NSString *link = [NSString stringWithFormat:@"![图片](使用建议附件/%@)", name];
        NSMutableAttributedString *insertion = [[NSMutableAttributedString alloc]
            initWithString:@"\n"
                attributes:textAttributes(14, NSColor.textColor)];
        [insertion appendAttributedString:[self imageText:image markdown:link]];
        [insertion
            appendAttributedString:[[NSAttributedString alloc]
                                       initWithString:@"\n"
                                           attributes:textAttributes(14, NSColor.textColor)]];
        [self insertText:insertion replacementRange:self.selectedRange];
        self.typingAttributes = textAttributes(14, NSColor.textColor);
        return YES;
    }
    NSString *plain = [board stringForType:NSPasteboardTypeString];
    if (plain) {
        [self insertText:plain replacementRange:self.selectedRange];
        return YES;
    }
    return NO;
}
- (void)paste:(id)sender {
    if (![self pasteFromBoard:NSPasteboard.generalPasteboard])
        NSBeep();
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    return [sender.draggingPasteboard.types containsObject:NSPasteboardTypeFileURL] ||
                   [NSImage canInitWithPasteboard:sender.draggingPasteboard]
               ? NSDragOperationCopy
               : NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSArray<NSURL *> *urls = [sender.draggingPasteboard
        readObjectsForClasses:@[ NSURL.class ]
                      options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
    NSString *ext = urls.firstObject.pathExtension.lowercaseString;
    if ([ext isEqualToString:@"md"] || [ext isEqualToString:@"markdown"]) {
        [self.owner acceptDrop:urls.firstObject];
        return YES;
    }
    return [self pasteFromBoard:sender.draggingPasteboard];
}
@end
