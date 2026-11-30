@implementation SKBlendKnob
- (BOOL)acceptsFirstResponder {
    return YES;
}
- (void)drawRect:(NSRect)dirty {
    NSPoint centre = NSMakePoint(self.bounds.size.width / 2, 116);
    auto arc = [&](double end, NSColor *color) {
        [color setStroke];
        NSBezierPath *p = [NSBezierPath bezierPath];
        p.lineWidth = 9;
        p.lineCapStyle = NSLineCapStyleRound;
        [p appendBezierPathWithArcWithCenter:centre
                                      radius:80
                                  startAngle:225
                                    endAngle:end
                                   clockwise:YES];
        [p stroke];
    };
    arc(-45, color(.23, .26, .28));
    if (self.value > 0)
        arc(225 - self.value * 270, self.enabled ? mint() : secondary());
    [color(.15, .18, .20) setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(centre.x - 66, 50, 132, 132)] fill];
    double angle = (225 - self.value * 270) * 3.141592653589793 / 180;
    line(NSMakePoint(centre.x + 48 * cos(angle), centre.y + 48 * sin(angle)),
         NSMakePoint(centre.x + 61 * cos(angle), centre.y + 61 * sin(angle)), mint(), 4);
    textIn([NSString stringWithFormat:@"%.1f%%", self.value * 100],
           NSMakeRect(centre.x - 64, 99, 128, 35), 26, NSColor.labelColor, YES, NO,
           NSTextAlignmentCenter);
    textIn(@"混合比例", NSMakeRect(centre.x - 64, 76, 128, 20), 12, secondary(), NO, NO,
           NSTextAlignmentCenter);
    textIn(@"A 原声", NSMakeRect(8, 26, 80, 22), 12, secondary(), NO, NO, NSTextAlignmentLeft);
    textIn(@"B 处理声", NSMakeRect(self.bounds.size.width - 88, 26, 80, 22), 12, mint(), NO, NO,
           NSTextAlignmentRight);
}
- (void)adjust:(double)amount {
    if (!self.enabled)
        return;
    self.value = std::clamp(std::round((self.value + amount) * 1000) / 1000, 0., 1.);
    self.needsDisplay = YES;
    [self sendAction:self.action to:self.target];
}
- (void)scrollWheel:(NSEvent *)event {
    if (event.momentumPhase != NSEventPhaseNone)
        return;
    // AppKit converts Shift + a vertical mouse wheel into horizontal scrolling.
    double axis = event.scrollingDeltaY;
    if ((event.modifierFlags & NSEventModifierFlagShift) && axis == 0)
        axis = event.scrollingDeltaX;
    double delta = event.hasPreciseScrollingDeltas ? axis * .2 : (axis > 0 ? 1 : axis < 0 ? -1 : 0);
    [self adjust:delta * ((event.modifierFlags & NSEventModifierFlagShift) ? .001 : .01)];
}
- (void)mouseDown:(NSEvent *)event {
    [self.window makeFirstResponder:self];
    self.lastY = event.locationInWindow.y;
}
- (void)mouseDragged:(NSEvent *)event {
    [self adjust:(event.locationInWindow.y - self.lastY) *
                 ((event.modifierFlags & NSEventModifierFlagShift) ? .0005 : .005)];
    self.lastY = event.locationInWindow.y;
}
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == 126 || event.keyCode == 124)
        [self adjust:.01];
    else if (event.keyCode == 125 || event.keyCode == 123)
        [self adjust:-.01];
    else
        [super keyDown:event];
}
- (NSString *)accessibilityRole {
    return NSAccessibilitySliderRole;
}
- (NSString *)accessibilityLabel {
    return @"分路混合比例";
}
- (id)accessibilityValue {
    return @(self.value * 100);
}
- (id)accessibilityMinValue {
    return @0;
}
- (id)accessibilityMaxValue {
    return @100;
}
- (BOOL)accessibilityPerformIncrement {
    [self adjust:.01];
    return YES;
}
- (BOOL)accessibilityPerformDecrement {
    [self adjust:-.01];
    return YES;
}
@end
@implementation SKReductionMeter
- (void)drawRect:(NSRect)dirty {
    [color(.23, .26, .28) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:4 yRadius:4] fill];
    NSRect rect = self.bounds;
    rect.size.width *= std::clamp(self.reduction / 36, 0., 1.);
    [NSColor.systemOrangeColor setFill];
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:4 yRadius:4] fill];
}
@end

@implementation SKApp (Parallel)
- (void)showParallel {
    if (![self canEdit] || !editor.state.audio.frames())
        return;
    [self stop];
    [self flushGain];
    parallelSource = editor.state.audio;
    parallelRange = editor.effective();
    parallelDraft = parallelSettings;
    ++parallelGeneration;
    self.parallelMode = 2;
    self.restoreKeyPanelAfterParallel = self.keyPanel.visible;
    [self.keyPanel orderOut:nil];
    self.parallelPanel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 720, 520)
                                                    styleMask:NSWindowStyleMaskTitled
                                                      backing:NSBackingStoreBuffered
                                                        defer:NO];
    self.parallelPanel.title = @"分路处理";
    self.parallelPanel.releasedWhenClosed = NO;
    NSView *v = [[SKPitchView alloc] initWithFrame:NSMakeRect(0, 0, 720, 520)];
    self.parallelPanel.contentView = v;
    auto text = [&](NSString *s, NSRect r, double size) {
        NSTextField *f = field(s, size);
        f.frame = r;
        [v addSubview:f];
        return f;
    };
    text(@"分路处理", NSMakeRect(24, 475, 400, 27), 20);
    text([NSString stringWithFormat:@"%@ · %@ → %@ · %.3f 秒",
                                    editor.state.selection.empty() ? @"整段" : @"选区",
                                    ns(timeText(parallelRange.begin / parallelSource.rate)),
                                    ns(timeText(parallelRange.end / parallelSource.rate)),
                                    parallelRange.size() / parallelSource.rate],
         NSMakeRect(24, 442, 672, 24), 12);
    text(@"A 路 · 原声", NSMakeRect(24, 408, 220, 24), 15);
    text(@"B 路效果", NSMakeRect(300, 408, 100, 24), 14);
    self.parallelEffect =
        [[NSPopUpButton alloc] initWithFrame:NSMakeRect(420, 406, 276, 28) pullsDown:NO];
    [self.parallelEffect addItemWithTitle:@"压缩"];
    [self.parallelEffect.menu addItem:NSMenuItem.separatorItem];
    [self.parallelEffect addItemWithTitle:@"更多效果（后续）"];
    [self.parallelEffect itemAtIndex:2].enabled = NO;
    [v addSubview:self.parallelEffect];
    self.blendKnob = [[SKBlendKnob alloc] initWithFrame:NSMakeRect(26, 190, 230, 218)];
    self.blendKnob.value = parallelDraft.mix;
    self.blendKnob.target = self;
    self.blendKnob.action = @selector(parallelChanged:);
    [v addSubview:self.blendKnob];
    auto edit = [&](NSString *label, NSString *unit, NSRect r, double value, NSString *tip) {
        text(label, NSMakeRect(r.origin.x - 91, r.origin.y + 2, 88, 23), 12);
        NSTextField *f = [[NSTextField alloc] initWithFrame:r];
        f.doubleValue = value;
        f.alignment = NSTextAlignmentRight;
        f.delegate = (id)self;
        f.target = self;
        f.action = @selector(parallelChanged:);
        f.toolTip = tip;
        [f setAccessibilityLabel:label];
        [v addSubview:f];
        if (unit.length)
            text(unit, NSMakeRect(NSMaxX(r) + 6, r.origin.y + 2, 34, 22), 11);
        return f;
    };
    auto c = parallelDraft.compressor;
    self.compressorFields = [NSMutableArray array];
    [self.compressorFields addObject:edit(@"阈值", @"dB", NSMakeRect(384, 354, 70, 26),
                                          c.thresholdDB, @"−60 至 0 dB")];
    [self.compressorFields
        addObject:edit(@"比例", @":1", NSMakeRect(606, 354, 66, 26), c.ratio, @"1:1 至 20:1")];
    [self.compressorFields
        addObject:edit(@"启动", @"ms", NSMakeRect(384, 305, 70, 26), c.attackMS, @"0.1 至 200 ms")];
    [self.compressorFields addObject:edit(@"释放", @"ms", NSMakeRect(606, 305, 66, 26), c.releaseMS,
                                          @"10 至 2000 ms")];
    [self.compressorFields addObject:edit(@"软拐点", @"dB", NSMakeRect(384, 256, 70, 26), c.kneeDB,
                                          @"0 至 24 dB；0 为硬拐点")];
    [self.compressorFields addObject:edit(@"补偿增益", @"dB", NSMakeRect(606, 256, 66, 26),
                                          c.makeupDB, @"B 路补偿增益，−24 至 +24 dB")];
    text(@"B 路压缩量", NSMakeRect(300, 221, 220, 22), 12);
    self.parallelReduction = text(@"0.0 dB", NSMakeRect(586, 221, 110, 22), 13);
    self.parallelReduction.alignment = NSTextAlignmentRight;
    self.parallelGRBar = [[SKReductionMeter alloc] initWithFrame:NSMakeRect(300, 203, 396, 9)];
    [v addSubview:self.parallelGRBar];
    self.parallelPeak = text(@"输出峰值 —", NSMakeRect(300, 178, 396, 22), 11);
    self.parallelPeak.textColor = secondary();
    self.parallelMixField =
        edit(@"混合", @"%", NSMakeRect(117, 163, 74, 26), parallelDraft.mix * 100,
             @"0 至 100%；0 原声、50 两路各半、100 处理声");
    text(@"滚轮 1% · Shift 精调 0.1%", NSMakeRect(24, 132, 250, 24), 11);
    self.parallelOutputField =
        edit(@"输出音量", @"dB", NSMakeRect(606, 148, 66, 26), parallelDraft.outputDB,
             @"两路混合后的独立输出音量，−60 至 +12 dB");
    self.parallelOutputSlider = [[NSSlider alloc] initWithFrame:NSMakeRect(300, 122, 396, 22)];
    self.parallelOutputSlider.minValue = -60;
    self.parallelOutputSlider.maxValue = 12;
    self.parallelOutputSlider.doubleValue = parallelDraft.outputDB;
    self.parallelOutputSlider.continuous = YES;
    self.parallelOutputSlider.target = self;
    self.parallelOutputSlider.action = @selector(parallelChanged:);
    [v addSubview:self.parallelOutputSlider];
    auto button = [&](NSString *title, NSRect r, NSInteger tag, SEL action) {
        SKActionButton *b = [[SKActionButton alloc] initWithFrame:r];
        b.title = title;
        b.tag = tag;
        b.target = self;
        b.action = action;
        b.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
        [v addSubview:b];
        return b;
    };
    self.parallelAuditions = [NSMutableArray array];
    NSArray *titles = @[ @"试听 A 原声", @"试听 B 处理声", @"试听混合" ];
    for (int i = 0; i < 3; ++i)
        [self.parallelAuditions addObject:button(titles[i], NSMakeRect(24 + i * 158, 76, 146, 34),
                                                 i, @selector(parallelAudition:))];
    self.parallelStop = button(@"停止", NSMakeRect(550, 76, 146, 34), 0, @selector(stopParallel:));
    NSButton *cancel = button(@"取消", NSMakeRect(24, 21, 146, 34), 0, @selector(cancelParallel:));
    cancel.keyEquivalent = @"\e";
    self.parallelApply =
        button(@"应用", NSMakeRect(550, 21, 146, 34), 0, @selector(parallelApplyAction:));
    self.parallelApply.keyEquivalent = @"\r";
    ((SKActionButton *)self.parallelApply).appearanceKind = 3;
    self.parallelStatus = text(@"两路已对齐 · 点击应用才生效\n选区边缘自动平滑 15 ms",
                               NSMakeRect(190, 18, 342, 40), 11);
    self.parallelStatus.maximumNumberOfLines = 2;
    self.parallelStatus.textColor = secondary();
    self.panelOpen = YES;
    [self.window beginSheet:self.parallelPanel completionHandler:nil];
    [self.parallelPanel makeFirstResponder:self.blendKnob];
    [self refreshParallelMeters];
    [self refresh];
}
- (ParallelSettings)readParallelSettings {
    auto number = [](NSTextField *f) {
        std::string text = inputText(f);
        size_t n = 0;
        double value;
        try {
            value = std::stod(text, &n);
        } catch (...) {
            throw std::runtime_error("请输入有效的数值。");
        }
        if (n != text.size() || !std::isfinite(value))
            throw std::runtime_error("请输入有效的数值。");
        return value;
    };
    ParallelSettings s;
    s.compressor = {number(self.compressorFields[0]), number(self.compressorFields[1]),
                    number(self.compressorFields[2]), number(self.compressorFields[3]),
                    number(self.compressorFields[4]), number(self.compressorFields[5])};
    s.mix = number(self.parallelMixField) / 100;
    s.outputDB = number(self.parallelOutputField);
    validateParallel(s);
    return s;
}
- (void)parallelChanged:(id)sender {
    if (!self.parallelPanel || self.busy)
        return;
    if (sender == self.blendKnob)
        self.parallelMixField.stringValue =
            [NSString stringWithFormat:@"%.1f", self.blendKnob.value * 100];
    if (sender == self.parallelOutputSlider)
        self.parallelOutputField.stringValue =
            [NSString stringWithFormat:@"%.1f", self.parallelOutputSlider.doubleValue];
    try {
        parallelDraft = [self readParallelSettings];
        self.blendKnob.value = parallelDraft.mix;
        self.blendKnob.needsDisplay = YES;
        self.parallelOutputSlider.doubleValue = parallelDraft.outputDB;
        if (parallelPreview)
            parallelPreview->set(parallelDraft, ParallelAudition(self.parallelMode));
        self.parallelApply.enabled = YES;
        for (NSButton *b in self.parallelAuditions)
            b.enabled = YES;
        self.parallelStatus.stringValue =
            parallelPreview ? @"试听中 · 调节平滑生效，尚未应用"
                            : @"两路已对齐 · 点击应用才生效\n选区边缘自动平滑 15 ms";
    } catch (const std::exception &e) {
        self.parallelStatus.stringValue = ns(e.what());
        self.parallelApply.enabled = NO;
        for (NSButton *b in self.parallelAuditions)
            b.enabled = NO;
    }
}
- (void)setParallelControlsEnabled:(BOOL)enabled {
    self.blendKnob.enabled = self.parallelMixField.enabled = self.parallelOutputField.enabled =
        self.parallelOutputSlider.enabled = self.parallelEffect.enabled =
            self.parallelApply.enabled = enabled;
    self.blendKnob.needsDisplay = YES;
    for (NSControl *c in self.compressorFields)
        c.enabled = enabled;
    for (NSButton *b in self.parallelAuditions)
        b.enabled = enabled;
}
- (void)parallelAudition:(id)sender {
    if (!self.parallelPanel || self.busy)
        return;
    try {
        parallelDraft = [self readParallelSettings];
    } catch (const std::exception &e) {
        self.parallelStatus.stringValue = ns(e.what());
        return;
    }
    self.parallelMode = [sender tag];
    if (parallelPreview && self.playing) {
        parallelPreview->set(parallelDraft, ParallelAudition(self.parallelMode));
        [self refreshParallelMeters];
        return;
    }
    [self.parallelPanel makeFirstResponder:self.blendKnob];
    [self stop];
    self.busy = YES;
    [self setParallelControlsEnabled:NO];
    self.parallelStatus.stringValue = @"正在准备试听…";
    self.status = @"正在准备分路试听…";
    [self refresh];
    auto cancellation = std::make_shared<std::atomic<bool>>(false);
    parallelCancellation = cancellation;
    uint64_t token = ++parallelGeneration;
    auto inputDocument = parallelSource;
    auto range = parallelRange;
    auto settings = parallelDraft;
    auto mode = ParallelAudition(self.parallelMode);
    auto result = std::make_shared<std::shared_ptr<ParallelProcessor>>();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *error = nil;
        try {
            *result = std::make_shared<ParallelProcessor>(
                inputDocument, range, settings, mode,
                [cancellation] { return cancellation->load(); });
        } catch (const std::exception &e) {
            error = ns(e.what());
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self.busy = NO;
            self->parallelCancellation.reset();
            if (token != self->parallelGeneration || cancellation->load() || !self.parallelPanel) {
                [self refresh];
                return;
            }
            [self setParallelControlsEnabled:YES];
            if (error)
                self.parallelStatus.stringValue = error;
            else {
                [self beginPlayback:range.begin
                              range:range
                           document:inputDocument
                            preview:YES
                          processor:*result];
                self.parallelStatus.stringValue =
                    self.playing ? @"试听中 · 可平滑切换 A / B / 混合，尚未应用"
                                 : @"试听未能开始，请检查音频输出";
            }
            [self refresh];
            [self refreshParallelMeters];
        });
    });
}
- (void)refreshParallelMeters {
    if (!self.parallelPanel)
        return;
    double gr = 0;
    float peak = 0;
    if (parallelPreview && !parallelMeters.empty()) {
        auto &m = parallelMeters.front();
        gr = m.reduction;
        peak = std::max(m.peaks[0], m.peaks[1]);
    }
    self.parallelReduction.stringValue = [NSString stringWithFormat:@"−%.1f dB", gr];
    self.parallelGRBar.reduction = gr;
    self.parallelGRBar.needsDisplay = YES;
    self.parallelPeak.stringValue =
        peak > 0 ? [NSString stringWithFormat:@"输出峰值 %+.1f dBFS%@", 20 * log10(peak),
                                              peak > 1 ? @" · 请降低输出" : @""]
                 : @"输出峰值 —";
    self.parallelPeak.textColor = peak > 1 ? NSColor.systemOrangeColor : secondary();
    for (NSButton *b in self.parallelAuditions) {
        ((SKActionButton *)b).appearanceKind =
            parallelPreview && b.tag == self.parallelMode ? 3 : 0;
        b.needsDisplay = YES;
    }
    self.parallelStop.enabled = self.playing && bool(parallelPreview);
    if (self.busy && parallelProgress)
        self.parallelStatus.stringValue =
            [NSString stringWithFormat:@"正在应用 %.0f%% · 可取消", parallelProgress->load() * 100];
}
- (void)stopParallel:(id)sender {
    [self stop];
    [self refresh];
}
- (void)cancelParallel:(id)sender {
    if (!self.parallelPanel)
        return;
    if (parallelCancellation)
        parallelCancellation->store(true);
    ++parallelGeneration;
    parallelProgress.reset();
    [self stop];
    [self.window endSheet:self.parallelPanel];
    [self.parallelPanel orderOut:nil];
    self.parallelPanel = nil;
    self.panelOpen = NO;
    parallelSource = Document();
    parallelRange = {};
    if (self.restoreKeyPanelAfterParallel)
        [self.keyPanel orderFront:nil];
    self.restoreKeyPanelAfterParallel = NO;
    self.status = @"分路处理已取消 · 音频未修改";
    [self refresh];
    [self.window makeFirstResponder:self.root.wave];
}
- (void)parallelApplyAction:(id)sender {
    if (!self.parallelPanel || self.busy)
        return;
    ParallelSettings settings;
    try {
        settings = [self readParallelSettings];
    } catch (const std::exception &e) {
        self.parallelStatus.stringValue = ns(e.what());
        return;
    }
    [self.parallelPanel makeFirstResponder:nil];
    [self stop];
    if (parallelIsIdentity(settings)) {
        parallelSettings = settings;
        [self cancelParallel:nil];
        self.status = @"分路参数不改变音频 · 保持原样";
        [self refresh];
        return;
    }
    if (keyCancellation)
        keyCancellation->store(true);
    parallelSource.keys = editor.state.audio.keys;
    self.busy = YES;
    [self setParallelControlsEnabled:NO];
    self.status = @"正在应用分路处理…";
    [self refresh];
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    parallelCancellation = cancel;
    auto progress = std::make_shared<std::atomic<double>>(0);
    parallelProgress = progress;
    uint64_t token = ++parallelGeneration;
    auto inputDocument = parallelSource;
    auto range = parallelRange;
    auto result = std::make_shared<Document>();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *error = nil;
        try {
            *result = parallelProcess(
                inputDocument, range, settings, [cancel] { return cancel->load(); },
                [progress](double p) { progress->store(p); });
        } catch (const std::exception &e) {
            error = ns(e.what());
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self.busy = NO;
            self->parallelCancellation.reset();
            self->parallelProgress.reset();
            if (token != self->parallelGeneration || cancel->load() || !self.parallelPanel) {
                [self refresh];
                return;
            }
            if (error) {
                [self setParallelControlsEnabled:YES];
                self.parallelStatus.stringValue = error;
                [self refresh];
                return;
            }
            // Keep any manual Key confirmation made before the sheet; only audio changes here.
            self->editor.commit(std::move(*result), self->editor.state.selection, "分路处理");
            self->parallelSettings = settings;
            [self.window endSheet:self.parallelPanel];
            [self.parallelPanel orderOut:nil];
            self.parallelPanel = nil;
            self.panelOpen = NO;
            self->parallelSource = Document();
            self->parallelRange = {};
            if (self.restoreKeyPanelAfterParallel)
                [self.keyPanel orderFront:nil];
            self.restoreKeyPanelAfterParallel = NO;
            self.status = @"分路处理已应用 · ⌘Z 一次撤销";
            [self refresh];
            [self.window makeFirstResponder:self.root.wave];
        });
    });
}
@end
