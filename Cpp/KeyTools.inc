static NSComboBox *keyPicker(NSRect frame) {
    NSComboBox *box = [[NSComboBox alloc] initWithFrame:frame];
    for (bool minor : {false, true})
        for (int tonic = 0; tonic < 12; ++tonic)
            [box addItemWithObjectValue:ns(keyName({tonic, minor}))];
    box.numberOfVisibleItems = 12;
    box.completes = YES;
    return box;
}
// The color belongs to the full Key, independent of automatic/confirmed status.
static NSColor *keyColor(MusicalKey key) {
    if (!key.known())
        return NSColor.secondaryLabelColor;
    double hue = fmod(.54 + (key.tonic + (key.minor ? 12 : 0)) * .38196601125, 1.);
    return [NSColor colorWithCalibratedHue:hue saturation:.62 brightness:.94 alpha:1];
}
static Document keyBoundaryPreview(const Document &source, Range range) {
    Frame fade = std::min<Frame>(range.size(), std::max<Frame>(1, llround(source.rate * .1)));
    return effect(source, {range.end - fade, range.end}, Effect::FadeOut);
}
@implementation SKKeyLane
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)dirty {
    [panelColor() setFill];
    fill(self.bounds);
    auto &map = self.owner->editor.state.audio.keys;
    [self removeAllToolTips];
    if (map.regions.empty()) {
        label(self.owner.analysingKeys ? @"正在识别调性… 仍可选择片段和试听" : @"尚无调性区间",
              NSMakePoint(48, 8), 12, secondary());
        return;
    }
    for (auto &r : map.regions) {
        double left = std::max(48., [self.owner.root.wave xAt:r.range.begin]);
        double right =
            std::min(self.bounds.size.width - 12, [self.owner.root.wave xAt:r.range.end]);
        if (right <= left)
            continue;
        NSColor *accent = keyColor(r.key);
        NSRect rect =
            NSMakeRect(left + 1, 3, std::max(1., right - left - 2), self.bounds.size.height - 6);
        [[accent colorWithAlphaComponent:.15] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:4 yRadius:4] fill];
        [(r.id == self.owner->selectedKeyID ? NSColor.whiteColor : accent) setStroke];
        NSBezierPath *border = [NSBezierPath bezierPathWithRoundedRect:rect xRadius:4 yRadius:4];
        border.lineWidth = r.id == self.owner->selectedKeyID ? 2 : 1;
        if (!r.confirmed && r.confidence < .35) {
            CGFloat dash[] = {4, 3};
            [border setLineDash:dash count:2 phase:0];
        }
        [border stroke];
        if (r.confirmed)
            line(NSMakePoint(left + 7, NSMaxY(rect) - 3),
                 NSMakePoint(std::min(right - 7, left + 27), NSMaxY(rect) - 3), accent, 2);
        textIn(ns(numberedKey(r.key)), NSMakeRect(left + 7, 8, std::max(1., right - left - 14), 18),
               12, accent, NO, NO, NSTextAlignmentLeft);
        // AppKit does not retain a tooltip owner. The view remains valid for this rectangle;
        // construct the text only when requested, never pass a temporary NSString as owner.
        [self addToolTipRect:rect owner:self userData:nil];
    }
    if (self.dragRegion) {
        double x = [self.owner.root.wave xAt:self.dragBoundary];
        line(NSMakePoint(x, 0), NSMakePoint(x, self.bounds.size.height), NSColor.whiteColor, 2);
    }
}
- (NSString *)view:(NSView *)view
    stringForToolTip:(NSToolTipTag)tag
               point:(NSPoint)point
            userData:(void *)data {
    SKApp *app = self.owner;
    if (!app)
        return @"";
    for (const auto &r : app->editor.state.audio.keys.regions) {
        double left = std::max(48., [app.root.wave xAt:r.range.begin]);
        double right = std::min(self.bounds.size.width - 12, [app.root.wave xAt:r.range.end]);
        if (point.x < left || point.x >= right)
            continue;
        return
            [NSString stringWithFormat:@"%@\n%@ – %@\n%@；单击选中，双击修正，拖动边界调整。",
                                       ns(numberedKey(r.key)),
                                       ns(timeText(r.range.begin / app->editor.state.audio.rate)),
                                       ns(timeText(r.range.end / app->editor.state.audio.rate)),
                                       r.confirmed          ? @"手动确认"
                                       : r.confidence < .35 ? @"不确定，请确认或修正"
                                                            : @"自动识别，请核对"];
    }
    return @"";
}
- (void)dealloc {
    [self removeAllToolTips];
}
- (NSInteger)boundaryAt:(NSPoint)point {
    if (!NSPointInRect(point, self.bounds))
        return -1;
    auto &regions = self.owner->editor.state.audio.keys.regions;
    NSInteger nearest = -1;
    double distance = 7;
    for (size_t i = 0; i + 1 < regions.size(); ++i) {
        if (regions[i].range.end != regions[i + 1].range.begin)
            continue;
        double x = [self.owner.root.wave xAt:regions[i].range.end];
        double delta = std::abs(point.x - x);
        if (x >= 48 && x <= self.bounds.size.width - 12 && delta < distance) {
            nearest = NSInteger(i);
            distance = delta;
        }
    }
    return nearest;
}
- (Frame)clampedBoundary:(Frame)frame {
    auto &regions = self.owner->editor.state.audio.keys.regions;
    for (size_t i = 0; i + 1 < regions.size(); ++i)
        if (regions[i].id == self.dragRegion)
            return std::clamp(frame, regions[i].range.begin + 1, regions[i + 1].range.end - 1);
    return frame;
}
- (void)resetCursorRects {
    [super resetCursorRects];
    auto &regions = self.owner->editor.state.audio.keys.regions;
    for (size_t i = 0; i + 1 < regions.size(); ++i) {
        if (regions[i].range.end != regions[i + 1].range.begin)
            continue;
        double x = [self.owner.root.wave xAt:regions[i].range.end];
        if (x >= 48 && x <= self.bounds.size.width - 12)
            [self addCursorRect:NSMakeRect(x - 6, 0, 12, self.bounds.size.height)
                         cursor:NSCursor.resizeLeftRightCursor];
    }
}
- (void)mouseDown:(NSEvent *)event {
    if (![self.owner canEdit])
        return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    auto regions = self.owner->editor.state.audio.keys.regions;
    self.dragRegion = 0;
    NSInteger boundary = [self boundaryAt:p];
    if (boundary >= 0) {
        auto &left = regions[size_t(boundary)];
        [self.owner chooseKeyRegion:left.id];
        [self.owner stop];
        self.dragRegion = left.id;
        self.draggingRight = YES;
        self.dragBoundary = left.range.end;
        [NSCursor.resizeLeftRightCursor set];
        return;
    }
    for (auto &r : regions)
        if (p.x >= [self.owner.root.wave xAt:r.range.begin] &&
            p.x < [self.owner.root.wave xAt:r.range.end]) {
            [self.owner chooseKeyRegion:r.id];
            if (event.clickCount == 2)
                [self.owner showKeyAnalysis];
            break;
        }
}
- (void)mouseDragged:(NSEvent *)event {
    if (!self.dragRegion || ![self.owner canEdit])
        return;
    self.dragBoundary = [self
        clampedBoundary:[self.owner.root.wave
                            frameAt:[self convertPoint:event.locationInWindow fromView:nil].x]];
    [NSCursor.resizeLeftRightCursor set];
    self.needsDisplay = YES;
}
- (void)mouseUp:(NSEvent *)event {
    if (self.dragRegion)
        [self.owner moveKeyBoundary:self.dragRegion frame:self.dragBoundary right:YES];
    self.dragRegion = 0;
    [self.window invalidateCursorRectsForView:self];
    self.needsDisplay = YES;
}
- (void)scrollWheel:(NSEvent *)event {
    [self.owner.root.wave scrollWheel:event];
}
@end

@implementation SKApp (KeyTools)
- (void)showKeyAnalysis {
    if (!editor.state.audio.frames())
        return;
    BOOL reopening = !self.keyPanel.visible;
    if (!self.keyPanel) {
        self.keyPanel = [[NSPanel alloc]
            initWithContentRect:NSMakeRect(0, 0, 526, 500)
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                NSWindowStyleMaskUtilityWindow
                        backing:NSBackingStoreBuffered
                          defer:NO];
        self.keyPanel.title = @"识别调性（Key）";
        self.keyPanel.releasedWhenClosed = NO;
        self.keyPanel.delegate = self;
        self.keyPanel.floatingPanel = YES;
        self.keyPanel.hidesOnDeactivate = YES;
        NSView *v = [[SKPitchView alloc] initWithFrame:NSMakeRect(0, 0, 526, 500)];
        self.keyPanel.contentView = v;
        auto addLabel = [&](NSString *text, double y, double size) {
            NSTextField *f = field(text, size);
            f.frame = NSMakeRect(22, y, 482, 25);
            [v addSubview:f];
            return f;
        };
        addLabel(@"识别参数", 456, 18);
        addLabel(@"分析窗口长度", 413, 13);
        self.keyWindowField = [[NSTextField alloc] initWithFrame:NSMakeRect(204, 412, 100, 26)];
        [v addSubview:self.keyWindowField];
        NSTextField *seconds = field(@"秒 · 每次判断参考的时长", 12);
        seconds.frame = NSMakeRect(314, 413, 190, 24);
        [v addSubview:seconds];
        addLabel(@"最短调性段长度", 376, 13);
        self.keyMinimumField = [[NSTextField alloc] initWithFrame:NSMakeRect(204, 375, 100, 26)];
        [v addSubview:self.keyMinimumField];
        seconds = field(@"秒 · 短变化合并到相邻段", 12);
        seconds.frame = NSMakeRect(314, 376, 190, 24);
        [v addSubview:seconds];
        auto action = [&](NSString *title, SEL selector, NSRect frame) {
            SKActionButton *b = [[SKActionButton alloc] initWithFrame:frame];
            b.title = title;
            b.target = self;
            b.action = selector;
            b.font = [NSFont systemFontOfSize:13];
            [v addSubview:b];
            return b;
        };
        self.keyApply =
            action(@"应用", @selector(applyKeyAnalysis:), NSMakeRect(394, 331, 110, 30));
        addLabel(@"修改参数后点应用；已确认区间会保留。", 334, 12);
        // Keep this explanatory line separate from the button's hit area.
        ((NSTextField *)v.subviews.lastObject).frame = NSMakeRect(22, 334, 360, 24);
        self.keyIndicator =
            [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(22, 304, 482, 10)];
        self.keyIndicator.indeterminate = NO;
        self.keyIndicator.minValue = 0;
        self.keyIndicator.maxValue = 100;
        [v addSubview:self.keyIndicator];
        self.keyStatus = addLabel(@"尚未分析", 274, 12);
        self.keyStatus.textColor = NSColor.secondaryLabelColor;
        addLabel(@"选中区间 · 确认或修正", 233, 17).frame = NSMakeRect(22, 233, 240, 25);
        self.keyRegionInfo = addLabel(@"点击波形上方的调性区间", 204, 12);
        self.keyRegionInfo.frame = NSMakeRect(22, 199, 240, 34);
        self.keyRegionInfo.maximumNumberOfLines = 2;
        self.keyRegionInfo.cell.wraps = YES;
        self.keyPiano = [[SKPiano alloc] initWithFrame:NSMakeRect(270, 195, 234, 78)];
        self.keyPiano.owner = self;
        [v addSubview:self.keyPiano];
        self.keyCorrection = keyPicker(NSMakeRect(22, 165, 230, 28));
        [v addSubview:self.keyCorrection];
        self.keyConfirm = action(@"确认 Key 与区间", @selector(confirmSelectedKey:),
                                 NSMakeRect(269, 163, 235, 30));
        NSTextField *a = field(@"起点（秒）", 12);
        a.frame = NSMakeRect(22, 127, 86, 22);
        [v addSubview:a];
        self.keyStart = [[NSTextField alloc] initWithFrame:NSMakeRect(111, 125, 132, 26)];
        [v addSubview:self.keyStart];
        a = field(@"终点（秒）", 12);
        a.frame = NSMakeRect(269, 127, 86, 22);
        [v addSubview:a];
        self.keyEnd = [[NSTextField alloc] initWithFrame:NSMakeRect(358, 125, 146, 26)];
        [v addSubview:self.keyEnd];
        self.keyAudition =
            action(@"试听 / 停止", @selector(auditionSelectedKey:), NSMakeRect(22, 78, 145, 30));
        NSButton *transpose =
            action(@"执行转调…", @selector(command:), NSMakeRect(359, 78, 145, 30));
        transpose.tag = 46;
        NSTextField *help =
            addLabel(@"识别与转调分开操作。浮窗可关闭，结果保留在当前音频中。", 32, 11);
        help.textColor = NSColor.secondaryLabelColor;
        [self.keyWindowField setAccessibilityLabel:@"分析窗口长度（秒）"];
        [self.keyMinimumField setAccessibilityLabel:@"最短调性段长度（秒）"];
        [self.keyPanel center];
    }
    if ((reopening || !editor.state.audio.keys.analysed) && !self.analysingKeys) {
        self.keyWindowField.doubleValue = editor.state.audio.keys.parameters.windowSeconds;
        self.keyMinimumField.doubleValue = editor.state.audio.keys.parameters.minimumSeconds;
    }
    [self.keyPanel makeKeyAndOrderFront:nil];
    if (selectedKeyID)
        [self fillKeyRegionFields:selectedKeyID];
    [self updateKeyPanel];
    if (!editor.state.audio.keys.analysed && !self.analysingKeys)
        [self applyKeyAnalysis:nil];
}
- (void)applyKeyAnalysis:(id)sender {
    if (self.analysingKeys || ![self canEdit] || !editor.state.audio.frames())
        return;
    KeyParameters parameters;
    try {
        auto parse = [&](NSTextField *field) {
            NSString *value = field.currentEditor ? field.currentEditor.string : field.stringValue;
            std::string s = str([value
                stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]);
            size_t n = 0;
            double v;
            try {
                v = std::stod(s, &n);
            } catch (...) {
                throw std::runtime_error("参数请输入秒数，例如 8 或 4.5。");
            }
            if (n != s.size())
                throw std::runtime_error("参数请输入秒数。");
            return v;
        };
        parameters = {parse(self.keyWindowField), parse(self.keyMinimumField)};
        validateKeyParameters(parameters);
    } catch (const std::exception &e) {
        self.keyStatus.stringValue = ns(e.what());
        return;
    }
    [self.keyPanel makeFirstResponder:nil];
    [self flushGain];
    auto snapshot = editor.state.audio;
    keySourceRevision = snapshot.revision;
    uint64_t token = ++keyGeneration;
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto progress = std::make_shared<std::atomic<double>>(0);
    keyCancellation = cancel;
    keyProgress = progress;
    self.analysingKeys = YES;
    [self refresh];
    auto result = std::make_shared<KeyMap>();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                *result = analyseKeys(
                    snapshot, parameters, [progress](double p) { progress->store(p); },
                    [cancel] { return cancel->load(); });
            } catch (const std::exception &e) {
                error = ns(e.what());
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token != self->keyGeneration)
                    return;
                self.analysingKeys = NO;
                self->keyCancellation.reset();
                self->keyProgress.reset();
                if (self->editor.state.audio.revision != snapshot.revision || cancel->load())
                    self.keyStatus.stringValue = @"本次识别已取消或音频已变化；可按应用重新分析。";
                else if (error)
                    self.keyStatus.stringValue = error;
                else {
                    self->editor.state.audio.keys = preserveConfirmed(
                        *result, self->editor.state.audio.keys, self->editor.state.audio.frames());
                    self.keyWindowField.doubleValue = parameters.windowSeconds;
                    self.keyMinimumField.doubleValue = parameters.minimumSeconds;
                    self.keyIndicator.doubleValue = 100;
                    self.keyStatus.stringValue =
                        [NSString stringWithFormat:@"识别完成 · %lu 个区间；虚线边框为不确定结果。",
                                                   self->editor.state.audio.keys.regions.size()];
                    self.status = @"调性识别完成 · 点击调性区间选择和核对";
                    if (!self->editor.state.audio.keys.regions.empty()) {
                        auto id = self->editor.state.audio.keys.regions.front().id;
                        for (auto &r : self->editor.state.audio.keys.regions)
                            if (r.range.begin <= self->editor.state.selection.begin &&
                                r.range.end > self->editor.state.selection.begin) {
                                id = r.id;
                                break;
                            }
                        // Populate the inspector without interrupting ongoing playback or changing
                        // selection.
                        self->selectedKeyID = id;
                        auto savedSelection = self->editor.state.selection;
                        [self fillKeyRegionFields:id];
                        self->editor.state.selection = savedSelection;
                    }
                }
                [self refresh];
            });
        }
    });
}
- (void)fillKeyRegionFields:(uint64_t)identifier {
    for (auto &r : editor.state.audio.keys.regions)
        if (r.id == identifier) {
            self.keyCorrection.stringValue = r.key.known() ? ns(keyName(r.key)) : @"";
            self.keyStart.stringValue =
                [NSString stringWithFormat:@"%.6f", r.range.begin / editor.state.audio.rate];
            self.keyEnd.stringValue =
                [NSString stringWithFormat:@"%.6f", r.range.end / editor.state.audio.rate];
            self.keyRegionInfo.stringValue =
                [NSString stringWithFormat:@"%@ · %@", ns(numberedKey(r.key)),
                                           r.confirmed          ? @"已确认"
                                           : r.confidence < .35 ? @"不确定"
                                                                : @"自动识别"];
            return;
        }
    self.keyRegionInfo.stringValue = @"点击波形上方的调性区间";
}
- (void)updateKeyPanel {
    if (self.analysingKeys && keySourceRevision != editor.state.audio.revision && keyCancellation)
        keyCancellation->store(true);
    BOOL can = [self canEdit];
    self.keyApply.enabled = !self.analysingKeys && can && editor.state.audio.frames();
    self.keyWindowField.enabled = self.keyMinimumField.enabled = !self.analysingKeys;
    bool selected = false;
    for (auto &r : editor.state.audio.keys.regions)
        if (r.id == selectedKeyID)
            selected = true;
    if (!selected) {
        selectedKeyID = 0;
        self.keyCorrection.stringValue = @"";
        self.keyStart.stringValue = @"";
        self.keyEnd.stringValue = @"";
        self.keyRegionInfo.stringValue = @"点击波形上方的调性区间";
    }
    self.keyConfirm.enabled = self.keyAudition.enabled = can && selected;
    self.keyCorrection.enabled = self.keyStart.enabled = self.keyEnd.enabled = can && selected;
    if (self.analysingKeys && keyProgress) {
        double progress = keyProgress->load() * 100;
        self.keyIndicator.doubleValue = progress;
        self.keyStatus.stringValue =
            [NSString stringWithFormat:@"分析中 %.0f%% · 仍可选择片段和试听", progress];
    }
}
- (void)chooseKeyRegion:(uint64_t)identifier {
    for (auto &r : editor.state.audio.keys.regions)
        if (r.id == identifier) {
            selectedKeyID = identifier;
            [self select:r.range];
            [self fillKeyRegionFields:identifier];
            [self updateKeyPanel];
            return;
        }
}
- (void)confirmSelectedKey:(id)sender {
    if (![self canEdit])
        return;
    try {
        auto text = [](NSTextField *f) {
            return str(f.currentEditor ? f.currentEditor.string : f.stringValue);
        };
        auto key = parseKey(text(self.keyCorrection));
        Range range{parseTime(text(self.keyStart), editor.state.audio.rate),
                    parseTime(text(self.keyEnd), editor.state.audio.rate)};
        [self.keyPanel makeFirstResponder:nil];
        Document next = editor.state.audio;
        confirmKeyRegion(next, selectedKeyID, key, range);
        editor.commit(std::move(next), range, "确认调性区间");
        [self chooseKeyRegion:selectedKeyID];
        self.status = @"调性区间已确认 · 重新识别会保留";
        [self refresh];
    } catch (const std::exception &e) {
        self.keyStatus.stringValue = ns(e.what());
    }
}
- (void)moveKeyBoundary:(uint64_t)identifier frame:(Frame)frame right:(BOOL)right {
    if (![self canEdit])
        return;
    try {
        Document next = editor.state.audio;
        uint64_t leftID = identifier;
        if (!right) {
            auto &regions = next.keys.regions;
            for (size_t i = 1; i < regions.size(); ++i)
                if (regions[i].id == identifier)
                    leftID = regions[i - 1].id;
        }
        if (!moveSharedKeyBoundary(next, leftID, frame))
            return;
        Range selected;
        for (auto &r : next.keys.regions)
            if (r.id == leftID) {
                selected = r.range;
                frame = r.range.end;
            }
        editor.commit(std::move(next), selected, "调整调性边界");
        [self chooseKeyRegion:leftID];
        [self refresh];
        Range audition{frame, std::min(editor.state.audio.frames(),
                                       frame + Frame(llround(editor.state.audio.rate)))};
        if (!audition.empty()) {
            Document preview = keyBoundaryPreview(editor.state.audio, audition);
            [self playFrom:audition.begin range:audition document:std::move(preview) preview:YES];
            self.status = @"分界已调整 · 试听后 1 秒，末尾 0.1 秒淡出";
        }
    } catch (const std::exception &e) {
        self.status = ns(e.what());
        [self refresh];
    }
}
- (void)auditionSelectedKey:(id)sender {
    if (![self canEdit])
        return;
    if (self.playing)
        [self stop];
    else {
        [self chooseKeyRegion:selectedKeyID];
        [self command:@30];
    }
    [self refresh];
}
@end
