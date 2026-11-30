// Native sheet for the duration-preserving pitch tool; included after presentation helpers.
@interface SKPitchView : NSView
@end
@implementation SKPitchView
- (void)drawRect:(NSRect)dirty {
    [panelColor() setFill];
    NSRectFill(self.bounds);
}
@end
@implementation SKApp (Transpose)
- (void)showTranspose {
    if (![self canEdit] || !editor.state.audio.frames())
        return;
    [self stop];
    self.pitchPanel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 480, 258)
                                                 styleMask:NSWindowStyleMaskTitled
                                                   backing:NSBackingStoreBuffered
                                                     defer:NO];
    self.pitchPanel.title = @"转调";
    self.pitchPanel.releasedWhenClosed = NO;
    self.pitchPanel.contentView = [[SKPitchView alloc] initWithFrame:NSMakeRect(0, 0, 480, 258)];
    NSView *v = self.pitchPanel.contentView;
    NSTextField *title = field(@"转调", 20);
    title.frame = NSMakeRect(24, 208, 430, 28);
    [v addSubview:title];
    NSTextField *scope =
        field(editor.state.selection.empty() ? @"处理整段音频 · 时长不变"
                                             : @"处理选区 · 时长不变，边界自动平滑",
              13);
    scope.frame = NSMakeRect(24, 176, 430, 22);
    [v addSubview:scope];
    NSTextField *name = field(@"升降半音", 13);
    name.frame = NSMakeRect(24, 129, 82, 24);
    [v addSubview:name];
    self.pitchField = [[NSTextField alloc] initWithFrame:NSMakeRect(114, 128, 84, 28)];
    self.pitchField.stringValue = @"0";
    self.pitchField.alignment = NSTextAlignmentRight;
    self.pitchField.target = self;
    self.pitchField.action = @selector(pitchValueChanged:);
    [self.pitchField setAccessibilityLabel:@"转调半音数"];
    [v addSubview:self.pitchField];
    for (int direction : {-1, 1}) {
        SKActionButton *b = [[SKActionButton alloc]
            initWithFrame:NSMakeRect(direction < 0 ? 206 : 239, 128, 28, 28)];
        b.title = direction < 0 ? @"−" : @"+";
        b.target = self;
        b.action = @selector(pitchValueChanged:);
        b.tag = direction;
        b.font = [NSFont systemFontOfSize:15];
        [b setAccessibilityLabel:direction < 0 ? @"降低一个半音" : @"升高一个半音"];
        [v addSubview:b];
        if (direction < 0)
            self.pitchDown = b;
        else
            self.pitchUp = b;
    }
    NSTextField *hint = field(@"正数升调，负数降调\n±24 半音 · 可输入 0.5 等小数", 12);
    hint.frame = NSMakeRect(282, 123, 180, 36);
    hint.textColor = NSColor.secondaryLabelColor;
    [v addSubview:hint];
    self.pitchStatus = field(@"试听前 5 秒，满意后应用；⌘Z 可撤销。", 12);
    self.pitchStatus.frame = NSMakeRect(24, 78, 432, 34);
    self.pitchStatus.textColor = NSColor.secondaryLabelColor;
    [v addSubview:self.pitchStatus];
    NSButton * (^action)(NSString *, NSInteger, SEL, CGFloat) =
        ^NSButton *(NSString *label, NSInteger tag, SEL selector, CGFloat x) {
            SKActionButton *b = [[SKActionButton alloc] initWithFrame:NSZeroRect];
            b.title = label;
            b.target = self;
            b.action = selector;
            b.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
            b.appearanceKind = tag == 1 ? 3 : 0;
            b.tag = tag;
            b.frame = NSMakeRect(x, 23, 128, 32);
            [v addSubview:b];
            return b;
        };
    NSButton *cancel = action(@"取消", 0, @selector(cancelTranspose:), 24);
    cancel.keyEquivalent = @"\e";
    self.pitchPreview = action(@"试听 5 秒", 0, @selector(transposeAction:), 176);
    self.pitchApply = action(@"应用", 1, @selector(transposeAction:), 328);
    self.pitchApply.keyEquivalent = @"\r";
    self.panelOpen = YES;
    [self.window beginSheet:self.pitchPanel completionHandler:nil];
    [self.pitchPanel makeFirstResponder:self.pitchField];
    [self refresh];
}
- (void)pitchValueChanged:(id)sender {
    if (sender == self.pitchDown || sender == self.pitchUp) {
        [self.pitchPanel makeFirstResponder:nil];
        double value = self.pitchField.doubleValue;
        if (!std::isfinite(value))
            value = 0;
        self.pitchField.doubleValue = std::clamp(value + [sender tag], -24., 24.);
    }
    [self stop];
    self.pitchPreview.title = @"试听 5 秒";
}
- (void)cancelTranspose:(id)sender {
    if (pitchCancellation)
        pitchCancellation->store(true);
    [self stop];
    [self.window endSheet:self.pitchPanel];
    [self.pitchPanel orderOut:nil];
    self.pitchPanel = nil;
    self.panelOpen = NO;
    self.status = @"转调已取消 · 音频未修改";
    [self refresh];
    [self.window makeFirstResponder:self.root.wave];
}
- (void)transposeAction:(id)sender {
    if (self.busy || !self.pitchPanel)
        return;
    BOOL apply = [sender tag] == 1;
    if (!apply && self.playing && self.previewing) {
        [self stop];
        self.pitchPreview.title = @"试听 5 秒";
        return;
    }
    double semitones;
    try {
        NSString *value = self.pitchField.currentEditor ? self.pitchField.currentEditor.string
                                                        : self.pitchField.stringValue;
        std::string text = str([value
            stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]);
        size_t parsed = 0;
        semitones = std::stod(text, &parsed);
        if (parsed != text.size() || !std::isfinite(semitones) || semitones < -24 || semitones > 24)
            throw std::runtime_error("invalid pitch");
    } catch (...) {
        self.pitchStatus.stringValue = @"请输入 −24 至 +24 半音，可输入小数。";
        return;
    }
    if (apply && semitones == 0) {
        [self cancelTranspose:nil];
        self.status = @"0 半音 · 音频保持原样";
        [self refresh];
        return;
    }
    [self.pitchPanel makeFirstResponder:nil];
    [self stop];
    self.busy = YES;
    self.pitchField.enabled = self.pitchDown.enabled = self.pitchUp.enabled =
        self.pitchApply.enabled = self.pitchPreview.enabled = NO;
    self.pitchStatus.stringValue = apply ? @"正在转调…" : @"正在准备试听…";
    self.status = self.pitchStatus.stringValue;
    [self refresh];
    auto next = std::make_shared<Editor>(editor);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    pitchCancellation = cancel;
    auto range = editor.effective();
    Range listen{range.begin,
                 std::min(range.end, range.begin + Frame(editor.state.audio.rate * 5))};
    Range previewRange{range.begin,
                       std::min(range.end, listen.end + Frame(editor.state.audio.rate * .1))};
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                next->flushGain();
                auto shifted = transpose(next->state.audio, apply ? range : previewRange, semitones,
                                         [cancel] { return cancel->load(); });
                if (apply)
                    next->commit(std::move(shifted), next->state.selection, "转调");
                else
                    next->state.audio = std::move(shifted);
            } catch (const std::exception &e) {
                error = ns(e.what());
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                self.busy = NO;
                self->pitchCancellation.reset();
                if (cancel->load()) {
                    [self refresh];
                    return;
                }
                self.pitchField.enabled = self.pitchDown.enabled = self.pitchUp.enabled =
                    self.pitchApply.enabled = self.pitchPreview.enabled = YES;
                if (error) {
                    self.pitchStatus.stringValue = error;
                    self.status = @"转调未完成 · 音频未修改";
                } else if (apply) {
                    self->editor = std::move(*next);
                    [self.window endSheet:self.pitchPanel];
                    [self.pitchPanel orderOut:nil];
                    self.pitchPanel = nil;
                    self.panelOpen = NO;
                    self.playhead = self->editor.state.selection.begin;
                    self.status =
                        [NSString stringWithFormat:@"已转调 %+.2f 半音 · ⌘Z 可撤销", semitones];
                    [self.window makeFirstResponder:self.root.wave];
                } else {
                    [self playFrom:listen.begin
                             range:listen
                          document:next->state.audio
                           preview:YES];
                    self.pitchStatus.stringValue = @"正在试听 · 尚未应用；可调整半音后再次试听。";
                    self.pitchPreview.title = @"停止试听";
                }
                [self refresh];
            });
        }
    });
}
@end
