@interface SKPitchView : NSView
@end
@implementation SKPitchView
- (void)drawRect:(NSRect)dirty {
    [panelColor() setFill];
    NSRectFill(self.bounds);
}
@end
static std::string inputText(NSTextField *field) {
    NSString *s = field.currentEditor ? field.currentEditor.string : field.stringValue;
    s = [s stringByReplacingOccurrencesOfString:@"−" withString:@"-"];
    s = [s stringByReplacingOccurrencesOfString:@"♯" withString:@"#"];
    s = [s stringByReplacingOccurrencesOfString:@"♭" withString:@"b"];
    return str([s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]);
}
@implementation SKApp (Transpose)
- (void)showTranspose {
    if (![self canEdit] || !editor.state.audio.frames())
        return;
    [self stop];
    self.pitchPanel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 550, 456)
                                                 styleMask:NSWindowStyleMaskTitled
                                                   backing:NSBackingStoreBuffered
                                                     defer:NO];
    self.pitchPanel.title = @"执行转调";
    self.pitchPanel.releasedWhenClosed = NO;
    NSView *v = [[SKPitchView alloc] initWithFrame:NSMakeRect(0, 0, 550, 456)];
    self.pitchPanel.contentView = v;
    auto labelAt = [&](NSString *s, double y, double size) {
        NSTextField *f = field(s, size);
        f.frame = NSMakeRect(24, y, 500, 24);
        [v addSubview:f];
        return f;
    };
    labelAt(@"执行转调", 411, 20);
    labelAt(@"处理范围", 366, 13);
    self.pitchScope =
        [[NSPopUpButton alloc] initWithFrame:NSMakeRect(160, 363, 366, 28) pullsDown:NO];
    [self.pitchScope addItemWithTitle:editor.state.selection.empty() ? @"整曲" : @"当前选区"];
    if (!editor.state.selection.empty())
        [self.pitchScope addItemWithTitle:@"整曲"];
    self.pitchScope.target = self;
    self.pitchScope.action = @selector(pitchValueChanged:);
    [v addSubview:self.pitchScope];
    labelAt(@"转调方式", 322, 13);
    self.pitchMode =
        [[NSPopUpButton alloc] initWithFrame:NSMakeRect(160, 319, 366, 28) pullsDown:NO];
    [self.pitchMode addItemsWithTitles:@[
        @"直接输入半音", @"目标 Key · 统一升降，保留转调关系", @"各段统一到同一目标 Key"
    ]];
    self.pitchMode.target = self;
    self.pitchMode.action = @selector(pitchValueChanged:);
    [v addSubview:self.pitchMode];
    labelAt(@"参考原 Key", 278, 13);
    self.pitchSource = keyPicker(NSMakeRect(160, 276, 366, 28));
    [v addSubview:self.pitchSource];
    labelAt(@"目标 Key", 237, 13);
    self.pitchTarget = keyPicker(NSMakeRect(160, 235, 366, 28));
    [v addSubview:self.pitchTarget];
    auto original = dominantKey(editor.state.audio.keys, editor.effective());
    self.pitchSource.stringValue = original.known() ? ns(keyName(original)) : @"";
    self.pitchTarget.stringValue = original.known() ? ns(keyName(original)) : @"C major";
    for (NSComboBox *box in @[ self.pitchSource, self.pitchTarget ]) {
        box.target = self;
        box.action = @selector(pitchValueChanged:);
        box.delegate = (id)self;
    }
    labelAt(@"升降半音", 190, 13);
    self.pitchField = [[NSTextField alloc] initWithFrame:NSMakeRect(160, 188, 94, 28)];
    self.pitchField.stringValue = @"0";
    self.pitchField.alignment = NSTextAlignmentRight;
    self.pitchField.target = self;
    self.pitchField.action = @selector(pitchValueChanged:);
    self.pitchField.delegate = (id)self;
    [self.pitchField setAccessibilityLabel:@"转调半音数"];
    [v addSubview:self.pitchField];
    for (int direction : {-1, 1}) {
        SKActionButton *b = [[SKActionButton alloc]
            initWithFrame:NSMakeRect(direction < 0 ? 262 : 298, 188, 30, 28)];
        b.title = direction < 0 ? @"−" : @"+";
        b.font = [NSFont systemFontOfSize:15];
        b.tag = direction;
        b.target = self;
        b.action = @selector(pitchValueChanged:);
        [b setAccessibilityLabel:direction < 0 ? @"降低一个半音" : @"升高一个半音"];
        [v addSubview:b];
        if (direction < 0)
            self.pitchDown = b;
        else
            self.pitchUp = b;
    }
    NSTextField *hint = field(@"±24 半音，支持小数\n速度与时长保持不变", 12);
    hint.frame = NSMakeRect(350, 184, 176, 36);
    [v addSubview:hint];
    self.pitchStatus = labelAt(@"试听后再执行；⌘Z 一次撤销。", 94, 12);
    self.pitchStatus.frame = NSMakeRect(24, 88, 502, 74);
    self.pitchStatus.maximumNumberOfLines = 4;
    self.pitchStatus.lineBreakMode = NSLineBreakByWordWrapping;
    self.pitchStatus.textColor = NSColor.secondaryLabelColor;
    auto action = [&](NSString *s, NSInteger tag, SEL selector, double x) {
        SKActionButton *b = [[SKActionButton alloc] initWithFrame:NSMakeRect(x, 26, 146, 34)];
        b.title = s;
        b.tag = tag;
        b.target = self;
        b.action = selector;
        b.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
        b.appearanceKind = tag == 1 ? 3 : 0;
        [v addSubview:b];
        return b;
    };
    NSButton *cancel = action(@"取消", 0, @selector(cancelTranspose:), 24);
    cancel.keyEquivalent = @"\e";
    self.pitchPreview = action(@"试听 5 秒", 0, @selector(transposeAction:), 202);
    self.pitchApply = action(@"执行转调", 1, @selector(transposeAction:), 380);
    self.pitchApply.keyEquivalent = @"\r";
    self.panelOpen = YES;
    [self.window beginSheet:self.pitchPanel completionHandler:nil];
    [self.pitchPanel makeFirstResponder:self.pitchField];
    [self updatePitchSummary];
    [self refresh];
}
- (std::vector<PitchOperation>)currentPitchPlan {
    Range range = self.pitchScope.indexOfSelectedItem == 1 ? Range{0, editor.state.audio.frames()}
                                                           : editor.effective();
    NSInteger mode = self.pitchMode.indexOfSelectedItem;
    if (mode == 0) {
        std::string text = inputText(self.pitchField);
        size_t parsed = 0;
        double n = std::stod(text, &parsed);
        if (parsed != text.size() || !std::isfinite(n) || n < -24 || n > 24)
            throw std::runtime_error("请输入 −24 至 +24 半音，可输入小数。");
        return allowedPitchPlan(editor.state.audio, {{range, n}});
    }
    auto target = parseKey(inputText(self.pitchTarget));
    if (mode == 1)
        return allowedPitchPlan(
            editor.state.audio,
            uniformKeyPlan(range, parseKey(inputText(self.pitchSource)), target));
    return normalizeKeyPlan(editor.state.audio, range, target);
}
- (void)updatePitchSummary {
    if (!self.pitchPanel || self.busy)
        return;
    NSInteger mode = self.pitchMode.indexOfSelectedItem;
    self.pitchField.enabled = self.pitchDown.enabled = self.pitchUp.enabled = mode == 0;
    self.pitchSource.enabled = mode == 1;
    self.pitchTarget.enabled = mode != 0;
    try {
        auto plan = [self currentPitchPlan];
        if (plan.empty()) {
            self.pitchStatus.stringValue = @"此范围已删除识别区，将跳过移调。";
            self.pitchApply.enabled = self.pitchPreview.enabled = NO;
            return;
        }
        NSMutableArray *parts = [NSMutableArray array];
        for (auto &op : plan)
            [parts addObject:[NSString stringWithFormat:@"%@ → %@：%+.2f 半音",
                                                        ns(timeText(op.range.begin /
                                                                    editor.state.audio.rate)),
                                                        ns(timeText(op.range.end /
                                                                    editor.state.audio.rate)),
                                                        op.semitones]];
        NSString *summary = [parts componentsJoinedByString:@"；"];
        self.pitchStatus.toolTip = summary;
        if (mode == 0)
            self.pitchStatus.stringValue = [NSString
                stringWithFormat:@"%+.2f 半音 · 试听后再执行；⌘Z 一次撤销。", plan[0].semitones];
        else if (mode == 1) {
            self.pitchField.doubleValue = plan[0].semitones;
            self.pitchStatus.stringValue =
                [NSString stringWithFormat:@"统一 %+.0f 半音，保留各段相对转调关系。\n请核对参考原 "
                                           @"Key；大小调性质不改变。",
                                           plan[0].semitones];
        } else
            self.pitchStatus.stringValue =
                [NSString stringWithFormat:@"%lu 个已确认区间分别转调：\n%@", plan.size(), summary];
        self.pitchApply.enabled = self.pitchPreview.enabled = YES;
    } catch (const std::exception &e) {
        self.pitchStatus.stringValue = self.pitchMode.indexOfSelectedItem == 0
                                           ? @"请输入 −24 至 +24 半音，可输入小数。"
                                           : ns(e.what());
        self.pitchApply.enabled = self.pitchPreview.enabled = NO;
    }
}
- (void)controlTextDidChange:(NSNotification *)notification {
    if (notification.object == self.keySemitoneField) {
        self.keyTargetUsesSemitones = YES;
        [self updateKeyTargetSummary];
        return;
    }
    if (notification.object == self.keyTargetField)
        self.keyTargetUsesSemitones = NO;
    if (notification.object == self.keyTargetField || notification.object == self.keyCurrentField) {
        [self updateKeyTargetSummary];
        return;
    }
    if (notification.object == self.root.wave.knob.fadeField)
        [self gainFadeChanged:notification.object];

    if (notification.object == self.pitchField || notification.object == self.pitchSource ||
        notification.object == self.pitchTarget)
        [self pitchValueChanged:notification.object];
}
- (void)comboBoxSelectionDidChange:(NSNotification *)notification {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (notification.object == self.keyCurrentField)
            [self updateKeyTargetSummary];
        else
            [self pitchValueChanged:notification.object];
    });
}
- (void)pitchValueChanged:(id)sender {
    if (self.busy || !self.pitchPanel)
        return;
    if (sender == self.pitchDown || sender == self.pitchUp) {
        [self.pitchPanel makeFirstResponder:nil];
        double v = self.pitchField.doubleValue;
        if (!std::isfinite(v))
            v = 0;
        self.pitchField.doubleValue = std::clamp(v + [sender tag], -24., 24.);
    }
    if (sender == self.pitchScope) {
        Range range = self.pitchScope.indexOfSelectedItem == 1
                          ? Range{0, editor.state.audio.frames()}
                          : editor.effective();
        auto key = dominantKey(editor.state.audio.keys, range);
        self.pitchSource.stringValue = key.known() ? ns(keyName(key)) : @"";
    }
    [self stop];
    self.pitchPreview.title = @"试听 5 秒";
    [self updatePitchSummary];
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
        [self updatePitchSummary];
        return;
    }
    std::vector<PitchOperation> plan;
    try {
        plan = [self currentPitchPlan];
    } catch (const std::exception &e) {
        self.pitchStatus.stringValue = ns(e.what());
        return;
    }
    if (apply && std::all_of(plan.begin(), plan.end(), [](auto &o) { return o.semitones == 0; })) {
        [self cancelTranspose:nil];
        self.status = @"0 半音 · 音频保持原样";
        [self refresh];
        return;
    }
    MusicalKey definedSource;
    if (self.pitchMode.indexOfSelectedItem == 1 && !editor.state.audio.keys.analysed)
        definedSource = parseKey(inputText(self.pitchSource));
    [self.pitchPanel makeFirstResponder:nil];
    [self stop];
    if (keyCancellation)
        keyCancellation->store(true);
    self.busy = YES;
    for (NSControl *c in @[
             self.pitchField, self.pitchDown, self.pitchUp, self.pitchSource, self.pitchTarget,
             self.pitchMode, self.pitchScope, self.pitchApply, self.pitchPreview
         ])
        c.enabled = NO;
    self.pitchStatus.stringValue = apply ? @"正在转调…" : @"正在准备试听…";
    self.status = self.pitchStatus.stringValue;
    [self refresh];
    auto next = std::make_shared<Editor>(editor);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    pitchCancellation = cancel;
    Range range{plan.front().range.begin, plan.back().range.end};
    Range listen{range.begin,
                 std::min(range.end, range.begin + Frame(editor.state.audio.rate * 5))};
    Frame previewEnd = std::min(range.end, listen.end + Frame(editor.state.audio.rate * .1));
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                next->flushGain();
                auto base = next->state.audio;
                if (definedSource.known()) {
                    base.keys.analysed = true;
                    base.keys.regions = {{{0, base.frames()}, {}, 0, false, 0}};
                    KeyMap manual;
                    manual.regions.push_back({range, definedSource, 1, true, 0});
                    base.keys = preserveConfirmed(base.keys, manual, base.frames());
                }
                auto shifted = transposePlan(
                    base, plan, [cancel] { return cancel->load(); }, apply ? -1 : previewEnd);
                if (apply)
                    next->commit(std::move(shifted), next->state.selection, "执行转调");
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
                self.pitchMode.enabled = self.pitchScope.enabled = YES;
                [self updatePitchSummary];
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
                    self->selectedKeyID = 0;
                    self.status = @"转调完成 · 时长不变 · ⌘Z 一次撤销";
                    [self.window makeFirstResponder:self.root.wave];
                } else {
                    [self playFrom:listen.begin
                             range:listen
                          document:next->state.audio
                           preview:YES];
                    self.pitchStatus.stringValue = @"正在试听 · 尚未执行转调；可调整后再次试听。";
                    self.pitchPreview.title = @"停止试听";
                }
                [self refresh];
            });
        }
    });
}
@end
