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
- (BOOL)acceptsFirstResponder {
    return YES;
}
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)dirty {
    [panelColor() setFill];
    fill(self.bounds);
    auto &map = self.owner->editor.state.audio.keys;
    [self removeAllToolTips];
    if (map.regions.empty()) {
        label(self.owner.analysingKeys ? @"正在识别调性… 仍可选择片段和试听"
                                       : @"右键空白处新建 Key 定义块",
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
        auto title = numberedKey(r.key) + (r.target ? " → " + keyTargetText(*r.target) : "");
        textIn(ns(title), NSMakeRect(left + 7, 8, std::max(1., right - left - 14), 18), 12, accent,
               NO, NO, NSTextAlignmentLeft);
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
            [NSString stringWithFormat:@"%@\n%@ – %@\n%@；右键可分割、修正或设置目标，拖动边界调整。",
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
    return [self boundaryAt:point right:nullptr];
}
- (NSInteger)boundaryAt:(NSPoint)point right:(BOOL *)right {
    if (!NSPointInRect(point, self.bounds))
        return -1;
    auto &regions = self.owner->editor.state.audio.keys.regions;
    NSInteger nearest = -1;
    double distance = 7;
    for (size_t i = 0; i < regions.size(); ++i) {
        for (bool end : {false, true}) {
            if (!end && i && regions[i - 1].range.end == regions[i].range.begin)
                continue;
            double x =
                [self.owner.root.wave xAt:end ? regions[i].range.end : regions[i].range.begin];
            double delta = std::abs(point.x - x);
            if (x >= 48 && x <= self.bounds.size.width - 12 && delta < distance) {
                nearest = NSInteger(i);
                distance = delta;
                if (right)
                    *right = end;
            }
        }
    }
    return nearest;
}
- (Frame)clampedBoundary:(Frame)frame {
    return clampKeyBoundary(self.owner->editor.state.audio, self.dragRegion, frame,
                            self.draggingRight);
}
- (void)resetCursorRects {
    [super resetCursorRects];
    auto &regions = self.owner->editor.state.audio.keys.regions;
    for (size_t i = 0; i < regions.size(); ++i) {
        for (bool end : {false, true}) {
            if (!end && i && regions[i - 1].range.end == regions[i].range.begin)
                continue;
            double x =
                [self.owner.root.wave xAt:end ? regions[i].range.end : regions[i].range.begin];
            if (x >= 48 && x <= self.bounds.size.width - 12)
                [self addCursorRect:NSMakeRect(x - 6, 0, 12, self.bounds.size.height)
                             cursor:NSCursor.resizeLeftRightCursor];
        }
    }
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) {
        [self rightMouseDown:event];
        return;
    }
    if (![self.owner canEdit])
        return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    auto regions = self.owner->editor.state.audio.keys.regions;
    self.dragRegion = 0;
    BOOL right = YES;
    NSInteger boundary = [self boundaryAt:p right:&right];
    if (boundary >= 0) {
        auto &left = regions[size_t(boundary)];
        [self.owner chooseKeyRegion:left.id];
        [self.owner stop];
        self.dragRegion = left.id;
        self.draggingRight = right;
        self.dragBoundary = right ? left.range.end : left.range.begin;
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
- (void)rightMouseDown:(NSEvent *)event {
    if (![self.owner canEdit])
        return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    if (!NSPointInRect(p, self.bounds) || p.x < 48 || p.x > self.bounds.size.width - 12)
        return;
    for (auto &r : self.owner->editor.state.audio.keys.regions)
        if (p.x >= [self.owner.root.wave xAt:r.range.begin] &&
            p.x < [self.owner.root.wave xAt:r.range.end]) {
            [self.owner showKeyTarget:r.id at:NSMakeRect(p.x, 3, 1, self.bounds.size.height - 6)];
            return;
        }
    double end = [self.owner.root.wave xAt:self.owner->editor.state.audio.frames()];
    if (p.x < end)
        [self.owner showKeyCreationAt:[self.owner.root.wave frameAt:p.x]
                                 rect:NSMakeRect(p.x, 3, 1, self.bounds.size.height - 6)];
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
        [self.owner moveKeyBoundary:self.dragRegion
                              frame:self.dragBoundary
                              right:self.draggingRight];
    self.dragRegion = 0;
    [self.window invalidateCursorRectsForView:self];
    self.needsDisplay = YES;
}
- (void)scrollWheel:(NSEvent *)event {
    [self.owner.root.wave scrollWheel:event];
}
@end

@implementation SKApp (KeyTools)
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
    [self.window makeFirstResponder:self.root.wave];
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
    if (self.keyCreatePopover.shown) {
        if (keyCreationSourceRevision != editor.state.audio.revision)
            [self.keyCreatePopover close];
        else if (self.keyCreationBusy && keyCreationProgress) {
            self.keyCreateIndicator.doubleValue = keyCreationProgress->load() * 100;
            self.keyCreateStatus.stringValue = [NSString
                stringWithFormat:@"正在识别点击后 %.2f 秒 · %.0f%%\n关闭此框可取消。",
                                 keyCreationAnalysisRange.size() / editor.state.audio.rate,
                                 self.keyCreateIndicator.doubleValue];
        }
    }
    if (self.analysingKeys && keySourceRevision != editor.state.audio.revision && keyCancellation)
        keyCancellation->store(true);
    BOOL can = [self canEdit];
    size_t pending = std::count_if(editor.state.audio.keys.regions.begin(),
                                   editor.state.audio.keys.regions.end(),
                                   [](auto &r) { return bool(r.target); });
    self.keyPlanSummary.stringValue = [NSString
        stringWithFormat:@"待执行 %zu 个区间 · %@\n右键 Key 块可分割、修正或设置目标", pending,
                         defaultTargetDo >= 0 ? ns("默认 " + numberedKey({defaultTargetDo, false}))
                                              : @"尚无默认调号"];
    self.keyApply.enabled = !self.analysingKeys && can && editor.state.audio.frames();
    self.keyWindowField.enabled = self.keyMinimumField.enabled = !self.analysingKeys && can;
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
    self.keyConfirm.enabled = can && selected;
    self.keyAudition.enabled = can && editor.state.audio.frames();
    self.keyAudition.title =
        keyAuditionOrigin && (self.playing || self.paused) ? @"停止试听" : @"从光标试听";
    self.keyCorrection.enabled = self.keyStart.enabled = self.keyEnd.enabled = can && selected;
    if (self.analysingKeys && keyProgress) {
        double progress = keyProgress->load() * 100;
        self.keyIndicator.doubleValue = progress;
        self.keyStatus.stringValue =
            [NSString stringWithFormat:@"分析中 %.0f%% · 仍可选择片段和试听", progress];
    }
}
- (void)chooseKeyRegion:(uint64_t)identifier {
    [self chooseKeyRegion:identifier keepingPlayback:NO];
}
- (void)chooseKeyRegion:(uint64_t)identifier keepingPlayback:(BOOL)keep {
    for (auto &r : editor.state.audio.keys.regions)
        if (r.id == identifier) {
            selectedKeyID = identifier;
            Range range = r.range;
            if (keep && (self.playing || self.paused)) {
                [self flushGain];
                editor.select(range);
                self.keyboardSelection = NO;
                [self refresh];
            } else {
                [self select:range];
            }
            [self fillKeyRegionFields:identifier];
            [self updateKeyPanel];
            [self.window makeFirstResponder:self.root.keyLane];
            return;
        }
}
- (void)restoreKeySelectionAfterHistory {
    if (self.window.firstResponder == self.root.keyLane) {
        auto selection = editor.state.selection;
        for (const auto &region : editor.state.audio.keys.regions)
            if (region.range.begin == selection.begin && region.range.end == selection.end) {
                selectedKeyID = region.id;
                break;
            }
    }
    [self fillKeyRegionFields:selectedKeyID];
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
        [self.window makeFirstResponder:self.root.wave];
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
        if (!sk::moveKeyBoundary(next, identifier, frame, right))
            return;
        Range selected;
        for (auto &r : next.keys.regions)
            if (r.id == identifier) {
                selected = r.range;
                frame = right ? r.range.end : r.range.begin;
            }
        editor.commit(std::move(next), selected, "调整调性边界");
        [self chooseKeyRegion:identifier];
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
    if (self.playing || (self.paused && keyAuditionOrigin)) {
        [self stop];
        [self refresh];
        return;
    }
    // Capture the cursor before stop/selection handling can reset it.
    Frame cursor = std::clamp<Frame>(self.playhead, 0, editor.state.audio.frames());
    Range range{cursor, editor.state.audio.frames()};
    if (range.empty()) {
        self.status = @"光标已在音频末尾，请先移动光标";
        [self refresh];
        return;
    }
    try {
        [self playFrom:cursor range:range document:editor.state.audio preview:YES pendingKeys:YES];
        if (self.playing) {
            keyAuditionOrigin = cursor;
            self.status =
                keyStream ? @"从光标实时预听移调 · 尚未应用" : @"从光标试听原声 · 尚无待执行目标";
        }
        [self refresh];
    } catch (const std::exception &e) {
        self.status = ns(e.what());
        [self refresh];
    }
}
@end
