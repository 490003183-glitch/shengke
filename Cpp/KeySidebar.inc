@interface SKKeyInspector : NSView
@end
@implementation SKKeyInspector
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)rect {
    [panelColor() setFill];
    fill(self.bounds);
}
@end

// A notation correction keeps the known mode; its "1" is not a minor tonic.
static MusicalKey keyDefinitionInput(const std::string &text, MusicalKey previous = {}) {
    if (text.find('=') != std::string::npos) {
        auto target = parseKeyTarget(text);
        if (target.numberedTonic < 0)
            throw std::runtime_error("请输入当前调号，例如 1=F。");
        bool minor = previous.known() && previous.minor;
        return {(target.numberedTonic + (minor ? 9 : 0)) % 12, minor};
    }
    return parseKey(text);
}
static bool keyDefinitionChanged(const std::string &text, MusicalKey previous) {
    // An unchanged unknown result must still allow an explicit semitone target.
    return text != numberedKey(previous) && !(keyDefinitionInput(text, previous) == previous);
}

@implementation SKApp (KeySidebar)
- (BOOL)keyInspectorVisible {
    return self.window.visible && self.root.tabs.selectedSegment == 2 && self.keyInspector &&
           self.root.inspectorScroll.documentView == self.keyInspector;
}
- (void)ensureKeyInspector {
    if (self.keyInspector)
        return;
    NSView *v = [[SKKeyInspector alloc] initWithFrame:NSMakeRect(0, 0, 280, 690)];
    self.keyInspector = v;
    auto caption = [&](NSString *text, double y, double size, double height = 24) {
        NSTextField *f = field(text, size);
        f.frame = NSMakeRect(18, y, 244, height);
        f.maximumNumberOfLines = 0;
        f.cell.wraps = YES;
        [v addSubview:f];
        return f;
    };
    auto action = [&](NSString *title, SEL selector, NSRect frame) {
        SKActionButton *b = [[SKActionButton alloc] initWithFrame:frame];
        b.title = title;
        b.target = self;
        b.action = selector;
        b.font = [NSFont systemFontOfSize:12];
        [v addSubview:b];
        return b;
    };
    auto number = [&](NSString *title, double y, NSString *accessibility) {
        caption(title, y + 3, 12).frame = NSMakeRect(18, y + 3, 126, 24);
        NSTextField *f = [[NSTextField alloc] initWithFrame:NSMakeRect(150, y, 112, 26)];
        [f setAccessibilityLabel:accessibility];
        [v addSubview:f];
        return f;
    };
    caption(@"调性识别与移调", 8, 17);
    self.keyPlanSummary = caption(@"右键 Key 块设置目标", 38, 11, 34);
    self.keyPlanSummary.textColor = secondary();
    self.keyPiano = [[SKPiano alloc] initWithFrame:NSMakeRect(18, 88, 244, 94)];
    self.keyPiano.owner = self;
    [v addSubview:self.keyPiano];
    self.keyWindowField = number(@"分析窗口（秒）", 201, @"分析窗口长度（秒）");
    self.keyMinimumField = number(@"最短段长（秒）", 238, @"最短调性段长度（秒）");
    self.keyApply =
        action(@"应用识别参数", @selector(applyKeyAnalysis:), NSMakeRect(18, 276, 244, 29));
    self.keyIndicator = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(18, 318, 244, 8)];
    self.keyIndicator.indeterminate = NO;
    self.keyIndicator.minValue = 0;
    self.keyIndicator.maxValue = 100;
    [v addSubview:self.keyIndicator];
    self.keyStatus = caption(@"修改参数后点击应用", 337, 11, 38);
    self.keyStatus.textColor = secondary();
    caption(@"选中区间 · 确认或修正", 384, 15);
    self.keyRegionInfo = caption(@"点击波形上方的调性区间", 414, 12);
    self.keyCorrection = keyPicker(NSMakeRect(18, 445, 244, 28));
    [v addSubview:self.keyCorrection];
    self.keyStart = number(@"起点（秒）", 484, @"Key 区间起点（秒）");
    self.keyEnd = number(@"终点（秒）", 521, @"Key 区间终点（秒）");
    self.keyConfirm =
        action(@"确认 Key 与区间", @selector(confirmSelectedKey:), NSMakeRect(18, 559, 244, 29));
    self.keyAudition =
        action(@"从光标试听", @selector(auditionSelectedKey:), NSMakeRect(18, 601, 244, 29));
    self.keyAudition.toolTip = @"从当前轨道光标听到末尾；已设目标按移调结果试听，未设置或已删除区间"
                               @"保持原声。试听不提交修改。";
    caption(@"空格 / 播放会实时预听移调。\n确认后点击「执行移调」才修改音频。", 645, 11, 40)
        .textColor = secondary();
}
- (void)showKeyAnalysis {
    BOOL reopening = ![self keyInspectorVisible];
    [self ensureKeyInspector];
    self.root.tabs.selectedSegment = 2;
    if ((reopening || !editor.state.audio.keys.analysed) && !self.analysingKeys) {
        self.keyWindowField.doubleValue = editor.state.audio.keys.parameters.windowSeconds;
        self.keyMinimumField.doubleValue = editor.state.audio.keys.parameters.minimumSeconds;
    }
    [self fillKeyRegionFields:selectedKeyID];
    [self refresh];
    [self.root layoutSubtreeIfNeeded];
    [self.root.inspectorScroll.contentView scrollToPoint:NSZeroPoint];
    if (editor.state.audio.frames() && !editor.state.audio.keys.analysed && !self.analysingKeys)
        [self applyKeyAnalysis:nil];
}
- (void)showKeyCreationAt:(Frame)frame rect:(NSRect)rect {
    if (![self canEdit] || frame < 0 || frame >= editor.state.audio.frames())
        return;
    Range gap{0, editor.state.audio.frames()};
    for (const auto &r : editor.state.audio.keys.regions) {
        if (frame >= r.range.begin && frame < r.range.end)
            return;
        if (r.range.end <= frame)
            gap.begin = std::max(gap.begin, r.range.end);
        if (r.range.begin > frame)
            gap.end = std::min(gap.end, r.range.begin);
    }
    [self.keyTargetPopover close];
    [self.keyCreatePopover close];
    [self cancelKeyCreationAnalysis];
    keyCreationGap = gap;
    keyCreationAnalysisRange = {
        frame, std::min(gap.end, frame + Frame(llround(editor.state.audio.rate * 20)))};
    keyCreationSourceRevision = editor.state.audio.revision;
    keyCreationDetected = {};
    // Only the next twenty seconds within this gap are analysed; no edit is committed yet.
    [self ensureKeyInspector];
    self.root.tabs.selectedSegment = 2;
    [self refresh];
    NSViewController *controller = [NSViewController new];
    NSView *v = [[SKKeyInspector alloc] initWithFrame:NSMakeRect(0, 0, 320, 296)];
    controller.view = v;
    auto caption = [&](NSString *text, double y) {
        NSTextField *f = field(text, 12);
        f.frame = NSMakeRect(16, y, 288, 22);
        [v addSubview:f];
        return f;
    };
    caption(@"新建 Key 定义块", 14).font = [NSFont boldSystemFontOfSize:16];
    caption(@"当前调号（不是移调目标）", 47);
    self.keyCreateValue = keyPicker(NSMakeRect(16, 73, 288, 28));
    self.keyCreateValue.placeholderString = @"正在识别，完成后自动填入…";
    [v addSubview:self.keyCreateValue];
    caption(@"起点（秒）", 112);
    caption(@"终点（秒）", 150);
    self.keyCreateStart = [[NSTextField alloc] initWithFrame:NSMakeRect(110, 109, 194, 28)];
    self.keyCreateEnd = [[NSTextField alloc] initWithFrame:NSMakeRect(110, 147, 194, 28)];
    self.keyCreateStart.stringValue =
        [NSString stringWithFormat:@"%.9f", gap.begin / editor.state.audio.rate];
    self.keyCreateEnd.stringValue =
        [NSString stringWithFormat:@"%.9f", gap.end / editor.state.audio.rate];
    [v addSubview:self.keyCreateStart];
    [v addSubview:self.keyCreateEnd];
    self.keyCreateIndicator =
        [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(16, 184, 288, 6)];
    self.keyCreateIndicator.indeterminate = NO;
    self.keyCreateIndicator.maxValue = 100;
    [v addSubview:self.keyCreateIndicator];
    self.keyCreateStatus = caption(@"正在识别点击位置之后的音频…", 201);
    self.keyCreateStatus.textColor = secondary();
    self.keyCreateStatus.frame = NSMakeRect(16, 199, 288, 42);
    self.keyCreateStatus.maximumNumberOfLines = 2;
    self.keyCreateStatus.cell.wraps = YES;
    NSButton *create = [NSButton buttonWithTitle:@"创建定义块"
                                          target:self
                                          action:@selector(createSelectedKeyRegion:)];
    create.frame = NSMakeRect(172, 250, 132, 30);
    self.keyCreateButton = create;
    [v addSubview:create];
    self.keyCreatePopover = [NSPopover new];
    self.keyCreatePopover.behavior = NSPopoverBehaviorTransient;
    self.keyCreatePopover.animates = NO;
    self.keyCreatePopover.delegate = self;
    self.keyCreatePopover.contentViewController = controller;
    [self.keyCreatePopover showRelativeToRect:rect
                                       ofView:self.root.keyLane
                                preferredEdge:NSRectEdgeMaxY];
    [self startKeyCreationAnalysis];
}
- (void)cancelKeyCreationAnalysis {
    ++keyCreationGeneration;
    if (keyCreationCancellation)
        keyCreationCancellation->store(true);
    keyCreationCancellation.reset();
    keyCreationProgress.reset();
    self.keyCreationBusy = NO;
}
- (void)popoverDidClose:(NSNotification *)notification {
    if (notification.object == self.keyCreatePopover)
        [self cancelKeyCreationAnalysis];
}
- (void)startKeyCreationAnalysis {
    uint64_t token = ++keyCreationGeneration;
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto progress = std::make_shared<std::atomic<double>>(0);
    keyCreationCancellation = cancel;
    keyCreationProgress = progress;
    auto snapshot = editor.state.audio.crop(keyCreationAnalysisRange);
    self.keyCreationBusy = YES;
    self.keyCreateValue.enabled = self.keyCreateButton.enabled = NO;
    self.keyCreateIndicator.doubleValue = 0;
    auto result = std::make_shared<KeyMap>();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                *result = analyseKeys(
                    snapshot, {20, 20}, [progress](double p) { progress->store(p); },
                    [cancel] { return cancel->load(); });
            } catch (const std::exception &e) {
                error = ns(e.what());
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token != self->keyCreationGeneration || cancel->load() ||
                    !self.keyCreatePopover.shown)
                    return;
                if (self->keyCreationSourceRevision != self->editor.state.audio.revision) {
                    [self.keyCreatePopover close];
                    return;
                }
                self.keyCreationBusy = NO;
                self->keyCreationCancellation.reset();
                self->keyCreationProgress.reset();
                self.keyCreateValue.enabled = self.keyCreateButton.enabled = YES;
                self.keyCreateIndicator.doubleValue = 100;
                self->keyCreationDetected = dominantKey(*result, {0, snapshot.frames()});
                self.keyCreateValue.placeholderString = @"1=F，或选择完整 Key";
                if (error)
                    self.keyCreateStatus.stringValue =
                        [@"识别未完成，可手动填写：" stringByAppendingString:error];
                else if (!self->keyCreationDetected.known())
                    self.keyCreateStatus.stringValue = @"这段音频未识别出调号，可手动填写或关闭。";
                else {
                    self.keyCreateValue.stringValue = ns(numberedKey(self->keyCreationDetected));
                    double confidence = 0;
                    for (auto &r : result->regions)
                        if (r.key == self->keyCreationDetected)
                            confidence += r.confidence * r.range.size() / snapshot.frames();
                    self.keyCreateStatus.stringValue = [NSString
                        stringWithFormat:
                            @"已参考点击后 %.2f 秒 · %@\n起止时间仍为整段空白，可修改。",
                            snapshot.seconds(),
                            confidence < .35 ? @"结果不确定，可修正" : @"已自动填入，可修正"];
                }
            });
        }
    });
}
- (void)createSelectedKeyRegion:(id)sender {
    if (![self canEdit] || !self.keyCreatePopover.shown || self.keyCreationBusy ||
        keyCreationSourceRevision != editor.state.audio.revision)
        return;
    try {
        MusicalKey key = keyDefinitionInput(inputText(self.keyCreateValue), keyCreationDetected);
        Range range{parseTime(inputText(self.keyCreateStart), editor.state.audio.rate),
                    parseTime(inputText(self.keyCreateEnd), editor.state.audio.rate)};
        if (range.begin < keyCreationGap.begin || range.end > keyCreationGap.end)
            throw std::runtime_error("起止时间必须在当前空白范围内。");
        [self flushGain];
        Document next = editor.state.audio;
        uint64_t identifier = createKeyRegion(next, key, range);
        [self stop];
        editor.commit(std::move(next), range, "新建 Key 定义块");
        [self.keyCreatePopover close];
        [self chooseKeyRegion:identifier];
        self.status = @"已创建 Key 定义块 · 右键可设置移调目标 · ⌘Z 撤销";
        [self refresh];
    } catch (const std::exception &e) {
        self.keyCreateStatus.stringValue = ns(e.what());
    }
}
- (void)showKeyTarget:(uint64_t)identifier at:(NSRect)rect {
    if (![self canEdit])
        return;
    Frame clickedFrame = [self.root.wave frameAt:NSMinX(rect)];
    [self.keyCreatePopover close];
    [self.keyTargetPopover close];
    [self chooseKeyRegion:identifier keepingPlayback:YES];
    [self showKeyAnalysis];
    auto it =
        std::find_if(editor.state.audio.keys.regions.begin(), editor.state.audio.keys.regions.end(),
                     [identifier](auto &r) { return r.id == identifier; });
    if (it == editor.state.audio.keys.regions.end())
        return;
    targetKeyID = identifier;
    NSViewController *controller = [NSViewController new];
    NSView *v = [[SKKeyInspector alloc] initWithFrame:NSMakeRect(0, 0, 320, 360)];
    controller.view = v;
    NSTextField *currentTitle = field(@"当前 Key · 修正识别", 15);
    currentTitle.frame = NSMakeRect(16, 57, 288, 24);
    [v addSubview:currentTitle];
    self.keyCurrentField = keyPicker(NSMakeRect(16, 87, 180, 29));
    self.keyCurrentField.stringValue = ns(numberedKey(it->key));
    self.keyCurrentField.placeholderString = @"1=F，或选择完整 Key";
    self.keyCurrentField.delegate = (id<NSComboBoxDelegate>)self;
    self.keyCurrentField.target = self;
    self.keyCurrentField.action = @selector(correctPopoverKey:);
    self.keyCurrentField.cell.sendsActionOnEndEditing = NO;
    [self.keyCurrentField setAccessibilityLabel:@"修正当前 Key"];
    [v addSubview:self.keyCurrentField];
    self.keyCurrentConfirm =
        [NSButton buttonWithTitle:@"确认修正" target:self action:@selector(correctPopoverKey:)];
    self.keyCurrentConfirm.frame = NSMakeRect(206, 87, 98, 29);
    [v addSubview:self.keyCurrentConfirm];
    NSTextField *title = field(@"转到目标 Key", 16);
    title.frame = NSMakeRect(16, 133, 288, 24);
    [v addSubview:title];
    self.keyTargetField = [[NSTextField alloc] initWithFrame:NSMakeRect(16, 168, 180, 29)];
    self.keyTargetField.placeholderString = @"+2、−3 或 1=F";
    self.keyTargetField.stringValue = it->target ? ns(keyTargetText(*it->target))
                                      : defaultTargetDo >= 0
                                          ? ns(numberedKey({defaultTargetDo, false}))
                                          : @"";
    self.keyTargetField.delegate = (id<NSTextFieldDelegate>)self;
    self.keyTargetField.target = self;
    self.keyTargetField.action = @selector(setSelectedKeyTarget:);
    self.keyTargetField.cell.sendsActionOnEndEditing = NO;
    [self.keyTargetField setAccessibilityLabel:@"目标调号或升降半音数"];
    [v addSubview:self.keyTargetField];
    SKActionButton *set = [[SKActionButton alloc] initWithFrame:NSMakeRect(206, 168, 98, 29)];
    set.title = @"设置目标";
    set.target = self;
    set.action = @selector(setSelectedKeyTarget:);
    self.keyTargetSet = set;
    [v addSubview:set];
    NSTextField *shiftLabel = field(@"升降半音", 13);
    shiftLabel.frame = NSMakeRect(16, 213, 80, 23);
    [v addSubview:shiftLabel];
    self.keySemitoneField = [[NSTextField alloc] initWithFrame:NSMakeRect(138, 209, 124, 29)];
    self.keySemitoneField.alignment = NSTextAlignmentCenter;
    self.keySemitoneField.delegate = (id<NSTextFieldDelegate>)self;
    self.keySemitoneField.target = self;
    self.keySemitoneField.action = @selector(setSelectedKeyTarget:);
    self.keySemitoneField.cell.sendsActionOnEndEditing = NO;
    [self.keySemitoneField setAccessibilityLabel:@"升降半音数"];
    self.keyTargetUsesSemitones = it->target && it->target->numberedTonic < 0;
    self.keySemitoneField.stringValue =
        self.keyTargetUsesSemitones ? ns(keyTargetText(*it->target)) : @"+0";
    [v addSubview:self.keySemitoneField];
    self.keySemitoneDown =
        [NSButton buttonWithTitle:@"−" target:self action:@selector(stepKeyTarget:)];
    self.keySemitoneUp =
        [NSButton buttonWithTitle:@"＋" target:self action:@selector(stepKeyTarget:)];
    self.keySemitoneDown.tag = -1;
    self.keySemitoneUp.tag = 1;
    self.keySemitoneDown.frame = NSMakeRect(98, 209, 32, 29);
    self.keySemitoneUp.frame = NSMakeRect(270, 209, 34, 29);
    self.keySemitoneDown.toolTip = @"降低 1 个半音";
    self.keySemitoneUp.toolTip = @"升高 1 个半音";
    [self.keySemitoneDown setAccessibilityLabel:@"降低一个半音"];
    [self.keySemitoneUp setAccessibilityLabel:@"升高一个半音"];
    [v addSubview:self.keySemitoneDown];
    [v addSubview:self.keySemitoneUp];
    self.keyTargetSummary = field(@"", 12);
    self.keyTargetSummary.frame = NSMakeRect(16, 250, 288, 40);
    self.keyTargetSummary.maximumNumberOfLines = 2;
    self.keyTargetSummary.cell.wraps = YES;
    [v addSubview:self.keyTargetSummary];
    NSTextField *help = field(
        @"输入 1= 调号可记为默认；加减按半音调整。\n点「设置目标」确认，再统一执行移调。", 11);
    help.textColor = secondary();
    help.frame = NSMakeRect(16, 307, 288, 36);
    help.maximumNumberOfLines = 2;
    help.cell.wraps = YES;
    [v addSubview:help];
    SKActionButton *split = [[SKActionButton alloc] initWithFrame:NSMakeRect(16, 14, 140, 29)];
    split.title = @"在此处分割 Key 块";
    split.target = self;
    split.action = @selector(splitSelectedKeyRegion:);
    split.tag = clickedFrame;
    split.enabled = it->range.begin < clickedFrame && clickedFrame < it->range.end;
    split.toolTip = split.enabled
        ? [NSString stringWithFormat:@"在 %@ 分割", preciseTime(clickedFrame, editor.state.audio.rate)]
        : @"请在 Key 块内部右键。";
    [v addSubview:split];
    SKActionButton *remove = [[SKActionButton alloc] initWithFrame:NSMakeRect(164, 14, 140, 29)];
    remove.title = @"删除识别区";
    remove.target = self;
    remove.action = @selector(deleteSelectedKeyRegion:);
    remove.toolTip = @"保留原音频，此范围将跳过移调；可撤销。";
    [v addSubview:remove];
    self.keyTargetPopover = [NSPopover new];
    self.keyTargetPopover.contentViewController = controller;
    self.keyTargetPopover.behavior = NSPopoverBehaviorTransient;
    self.keyTargetPopover.animates = NO;
    [self updateKeyTargetSummary];
    [self.keyTargetPopover showRelativeToRect:rect
                                       ofView:self.root.keyLane
                                preferredEdge:NSRectEdgeMaxY];
    [self.keyTargetField selectText:nil];
}
- (KeyTarget)keyTargetDraft {
    auto text =
        inputText(self.keyTargetUsesSemitones ? self.keySemitoneField : self.keyTargetField);
    auto target =
        parseKeyTarget(str([ns(text) stringByReplacingOccurrencesOfString:@"−" withString:@"-"]));
    if (self.keyTargetUsesSemitones && target.numberedTonic >= 0)
        throw std::runtime_error("半音框请输入 -24 至 +24 的数值。");
    return target;
}
- (void)stepKeyTarget:(id)sender {
    if (![self canEdit] || !self.keyTargetPopover.shown)
        return;
    try {
        for (auto &r : editor.state.audio.keys.regions)
            if (r.id == targetKeyID) {
                if (keyDefinitionChanged(inputText(self.keyCurrentField), r.key))
                    throw std::runtime_error("请先确认当前 Key 的修正。");
                double shift =
                    !self.keyTargetUsesSemitones && inputText(self.keyTargetField).empty()
                        ? 0
                        : targetShift(r.key, [self keyTargetDraft]);
                shift = std::clamp(shift + ([sender tag] < 0 ? -1 : 1), -24., 24.);
                [self.keyTargetPopover.contentViewController.view.window makeFirstResponder:nil];
                self.keyTargetUsesSemitones = YES;
                self.keySemitoneField.stringValue = ns(keyTargetText({-1, shift}));
                [self updateKeyTargetSummary];
                return;
            }
    } catch (const std::exception &e) {
        self.keyTargetSummary.stringValue = ns(e.what());
    }
}
- (void)updateKeyTargetSummary {
    self.keyTargetSet.enabled = NO;
    self.keySemitoneDown.enabled = self.keySemitoneUp.enabled = NO;
    for (auto &r : editor.state.audio.keys.regions)
        if (r.id == targetKeyID) {
            try {
                if (keyDefinitionChanged(inputText(self.keyCurrentField), r.key))
                    throw std::runtime_error("当前 Key 有待确认的修改，请先点「确认修正」。");
                if (!self.keyTargetUsesSemitones && inputText(self.keyTargetField).empty()) {
                    self.keySemitoneField.stringValue = @"+0";
                    self.keySemitoneDown.enabled = self.keySemitoneUp.enabled = [self canEdit];
                    self.keyTargetSummary.stringValue = @"输入目标调号，或用 −／＋ 调整半音。";
                    return;
                }
                auto target = [self keyTargetDraft];
                double shift = targetShift(r.key, target);
                NSString *destination = ns(keyTargetText(target));
                if (target.numberedTonic < 0 && r.key.known() &&
                    std::abs(shift - std::round(shift)) < 1e-9) {
                    int tonic =
                        (r.key.tonic + (r.key.minor ? 3 : 0) + int(std::round(shift)) + 48) % 12;
                    destination = ns(numberedKey({tonic, false}));
                }
                if (self.keyTargetUsesSemitones && !self.keyTargetField.currentEditor)
                    self.keyTargetField.stringValue = destination;
                if (!self.keyTargetUsesSemitones && !self.keySemitoneField.currentEditor)
                    self.keySemitoneField.stringValue = ns(keyTargetText({-1, shift}));
                self.keyTargetSummary.stringValue =
                    [NSString stringWithFormat:@"%@ → %@\n升降 %+.2f 半音 · 播放预听，执行后应用",
                                               ns(numberedKey(r.key)), destination, shift];
                self.keyTargetSet.enabled = [self canEdit];
                self.keySemitoneDown.enabled = [self canEdit] && shift > -24;
                self.keySemitoneUp.enabled = [self canEdit] && shift < 24;
            } catch (const std::exception &e) {
                self.keyTargetSummary.stringValue = ns(e.what());
            }
            return;
        }
    [self.keyTargetPopover close];
}
- (void)refreshPlayingKeyTargets {
    if ((!self.playing && !self.paused) || !keyPlaybackMode ||
        playback.revision != editor.state.audio.revision)
        return;
    const auto oldPlan = pendingKeyPlan(playback);
    const auto newPlan = pendingKeyPlan(editor.state.audio);
    if (std::equal(oldPlan.begin(), oldPlan.end(), newPlan.begin(), newPlan.end(),
                   [](const PitchOperation &a, const PitchOperation &b) {
                       return a.range.begin == b.range.begin && a.range.end == b.range.end &&
                              a.semitones == b.semitones;
                   }))
        return;
    bool paused = self.paused;
    auto auditionOrigin = keyAuditionOrigin;
    [self playFrom:self.playhead range:playRange document:editor.state.audio
           preview:self.previewing pendingKeys:YES];
    keyAuditionOrigin = auditionOrigin;
    if (paused && self.playing)
        [self command:@35];
}
- (void)correctPopoverKey:(id)sender {
    if (![self canEdit] || !self.keyTargetPopover.shown)
        return;
    try {
        [self flushGain];
        Document next = editor.state.audio;
        auto it = std::find_if(next.keys.regions.begin(), next.keys.regions.end(),
                               [&](auto &r) { return r.id == targetKeyID; });
        if (it == next.keys.regions.end())
            throw std::runtime_error("该 Key 块已变化，请重新选择。");
        auto key = keyDefinitionInput(inputText(self.keyCurrentField), it->key);
        bool changed = !(key == it->key) || !it->confirmed;
        it->key = key;
        it->confirmed = true;
        it->confidence = 1;
        if (changed) {
            editor.commit(std::move(next), editor.state.selection, "修正当前 Key");
            [self refreshPlayingKeyTargets];
        }
        [self.keyCurrentField.window makeFirstResponder:nil];
        self.keyCurrentField.stringValue = ns(numberedKey(key));
        [self fillKeyRegionFields:targetKeyID];
        [self updateKeyTargetSummary];
        self.status = @"当前 Key 已修正 · 移调目标保留，半音数重新计算 · ⌘Z 可撤销";
        [self refresh];
    } catch (const std::exception &e) {
        self.keyTargetSummary.stringValue = ns(e.what());
    }
}
- (void)setSelectedKeyTarget:(id)sender {
    if (![self canEdit])
        return;
    try {
        auto target = [self keyTargetDraft];
        Document next = editor.state.audio;
        for (auto &r : next.keys.regions)
            if (r.id == targetKeyID && keyDefinitionChanged(inputText(self.keyCurrentField), r.key))
                throw std::runtime_error("请先确认当前 Key 的修正，再设置移调目标。");
        setKeyTarget(next, targetKeyID, target);
        int oldDefault = defaultTargetDo;
        if (target.numberedTonic >= 0) {
            defaultTargetDo = target.numberedTonic;
            try {
                [self savePreferences];
            } catch (...) {
                defaultTargetDo = oldDefault;
                throw;
            }
        }
        editor.commit(std::move(next), editor.state.selection, "设置移调目标");
        [self refreshPlayingKeyTargets];
        [self.keyTargetPopover close];
        self.status = @"目标已设置 · 可继续右键其他区间，最后点击执行移调";
        [self refresh];
    } catch (const std::exception &e) {
        self.keyTargetSummary.stringValue = ns(e.what());
    }
}
- (void)splitSelectedKeyRegion:(NSButton *)sender {
    if (![self canEdit] || !self.keyTargetPopover.shown ||
        sender.superview != self.keyTargetPopover.contentViewController.view)
        return;
    try {
        Document next = editor.state.audio;
        auto right = splitKeyRegion(next, targetKeyID, sender.tag);
        editor.commit(std::move(next), right.range, "分割 Key 块");
        [self.keyTargetPopover close];
        targetKeyID = 0;
        [self chooseKeyRegion:right.id keepingPlayback:YES];
        self.status = @"已分割 Key 块 · 已选中右段，可修正调号或设置移调目标";
        [self refresh];
    } catch (const std::exception &e) {
        self.keyTargetSummary.stringValue = ns(e.what());
    }
}
- (void)deleteSelectedKeyRegion:(id)sender {
    if (![self canEdit])
        return;
    try {
        Document next = editor.state.audio;
        deleteKeyRegion(next, targetKeyID);
        editor.commit(std::move(next), editor.state.selection, "删除识别区");
        [self refreshPlayingKeyTargets];
        selectedKeyID = targetKeyID = 0;
        [self.keyTargetPopover close];
        self.status = @"已删除识别区 · 原音频保留，此范围跳过移调 · 可撤销";
        [self refresh];
    } catch (const std::exception &e) {
        self.keyTargetSummary.stringValue = ns(e.what());
    }
}
- (void)executeKeyTargets:(id)sender {
    if (![self canEdit] || self.analysingKeys)
        return;
    [self.keyTargetPopover close];
    [self stop];
    [self flushGain];
    try {
        auto plan = pendingKeyPlan(editor.state.audio);
        if (plan.empty()) {
            self.status = @"请先右键 Key 区间设置目标";
            [self refresh];
            return;
        }
        auto snapshot = editor.state.audio;
        Range selection = editor.state.selection;
        auto result = std::make_shared<Document>();
        [self perform:@"正在执行移调…"
            task:[snapshot, plan, result] {
                *result = transposePlan(snapshot, plan);
                for (auto &r : result->keys.regions)
                    r.target.reset();
            }
            completion:^{
                self->editor.commit(*result, selection, "执行移调");
                self->selectedKeyID = 0;
                self.status = @"移调完成 · 时长不变 · 可一次撤销";
            }];
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
    }
}
@end
