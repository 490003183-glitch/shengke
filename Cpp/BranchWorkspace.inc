@interface SKBranchCanvas : NSView
@property(weak) SKApp *owner;
@property NSInteger track, dragging;
- (AutomationCurve *)curve;
- (double)minimum;
- (double)maximum;
- (Frame)frameAt:(double)x;
@end
@interface SKBranchTrack : NSView
@property(weak) SKApp *owner;
@property NSInteger index, effect, parameter;
@property NSTextField *title, *gain;
@property NSButton *solo, *mute, *add, *remove, *bypass;
@property NSPopUpButton *inserts, *automation;
@property SKBranchCanvas *canvas;
- (instancetype)initWithOwner:(SKApp *)owner index:(NSInteger)index;
- (void)refresh;
- (void)rebuildParameters;
@end
@interface SKBranchWorkspace : NSView
@property(weak) SKApp *owner;
@property NSTextField *title, *hint;
@property NSButton *listen, *stop, *apply, *cancel;
@property NSScrollView *trackScroll;
@property NSView *trackContent;
@end

static double branchNumber(NSString *text, bool gain) {
    NSString *s = [[text lowercaseString]
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (gain && ([s containsString:@"∞"] || [s isEqual:@"-inf"] || [s isEqual:@"−inf"]))
        return branchSilenceDB;
    s = [s stringByReplacingOccurrencesOfString:@"−" withString:@"-"];
    size_t used = 0;
    std::string value = str(s);
    double number = std::stod(value, &used);
    if (used != value.size() || !std::isfinite(number))
        throw std::runtime_error("请输入有效数值。");
    return number;
}
static NSString *branchValue(double v, bool gain) {
    return gain && v <= branchSilenceDB ? @"−∞" : [NSString stringWithFormat:@"%.3f", v];
}
@implementation SKBranchCanvas
- (BOOL)acceptsFirstResponder {
    return YES;
}
- (AutomationCurve *)curve {
    SKBranchTrack *row = (SKBranchTrack *)self.owner.branchTracks[self.track];
    auto &track = self.owner->branchGraph.tracks[self.track];
    if (row.effect >= 0 && row.effect < NSInteger(track.effects.size()) && row.parameter >= 0 &&
        row.parameter < NSInteger(track.effects[row.effect].parameters.size()))
        return &track.effects[row.effect].parameters[row.parameter].curve;
    return &track.gain;
}
- (EffectParameter *)parameter {
    SKBranchTrack *row = (SKBranchTrack *)self.owner.branchTracks[self.track];
    auto &track = self.owner->branchGraph.tracks[self.track];
    if (row.effect >= 0 && row.effect < NSInteger(track.effects.size()) && row.parameter >= 0 &&
        row.parameter < NSInteger(track.effects[row.effect].parameters.size()))
        return &track.effects[row.effect].parameters[row.parameter];
    return nullptr;
}
- (double)minimum {
    return [self parameter] ? [self parameter]->minimum : branchSilenceDB;
}
- (double)maximum {
    return [self parameter] ? [self parameter]->maximum : 18;
}
- (double)xAt:(Frame)f {
    return 8 + (f - self.owner->branchViewStart) / self.owner->branchViewLength *
                   (self.bounds.size.width - 16);
}
- (Frame)frameAt:(double)x {
    return std::clamp<Frame>(
        llround(self.owner->branchViewStart +
                (x - 8) / (self.bounds.size.width - 16) * self.owner->branchViewLength),
        0, self.owner->parallelRange.size() - 1);
}
- (double)yAt:(double)v {
    return 18 + (v - [self minimum]) / ([self maximum] - [self minimum]) *
                    (self.bounds.size.height - 44);
}
- (double)valueAt:(double)y {
    double v = std::clamp([self minimum] + (y - 18) / (self.bounds.size.height - 44) *
                                               ([self maximum] - [self minimum]),
                          [self minimum], [self maximum]);
    if ([self parameter] && [self parameter]->discrete)
        v = std::round(v);
    return v;
}
- (void)drawRect:(NSRect)rect {
    [color(.075, .095, .11) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:6 yRadius:6] fill];
    auto &source = self.owner->parallelSource;
    auto range = self.owner->parallelRange;
    NSColor *accent = self.track == 0   ? mint()
                      : self.track == 1 ? NSColor.systemBlueColor
                                        : NSColor.systemOrangeColor;
    double w = self.bounds.size.width, h = self.bounds.size.height, mid = (h - 18) / 2;
    NSBezierPath *wave = [NSBezierPath bezierPath];
    for (int x = 8; x < w - 8; ++x) {
        Frame a = [self frameAt:x] + range.begin,
              b = std::min(range.end, std::max(a + 1, [self frameAt:x + 1] + range.begin));
        auto peak = source.peak({a, b}, 0);
        if (source.channels > 1)
            peak.add(source.peak({a, b}, 1));
        [wave moveToPoint:NSMakePoint(x, mid + std::clamp(double(peak.low), -1., 1.) * mid * .82)];
        [wave lineToPoint:NSMakePoint(x, mid + std::clamp(double(peak.high), -1., 1.) * mid * .82)];
    }
    [[accent colorWithAlphaComponent:.28] setStroke];
    wave.lineWidth = 1;
    [wave stroke];
    for (int i = 0; i <= 4; ++i) {
        double x = 8 + (w - 16) * i / 4;
        line(NSMakePoint(x, 8), NSMakePoint(x, h - 20), color(.18, .21, .24), .5);
        Frame f = [self frameAt:x] + range.begin;
        label(ns(timeText(f / source.rate)), NSMakePoint(std::min(x + 2, w - 94), h - 17), 9,
              secondary());
    }
    if (![self parameter]) {
        double y = [self yAt:0];
        line(NSMakePoint(8, y), NSMakePoint(w - 8, y), color(.4, .42, .44), .5);
        label(@"0 dB", NSMakePoint(10, y + 3), 9, secondary());
    }
    auto *curve = [self curve];
    NSBezierPath *path = [NSBezierPath bezierPath];
    for (int x = 8; x < w - 8; ++x) {
        auto point = NSMakePoint(x, [self yAt:curve->at([self frameAt:x])]);
        if (x == 8)
            [path moveToPoint:point];
        else
            [path lineToPoint:point];
    }
    [accent setStroke];
    path.lineWidth = 2;
    [path stroke];
    for (size_t i = 0; i < curve->points.size(); ++i) {
        auto &p = curve->points[i];
        double x = [self xAt:p.frame];
        if (x < 8 || x > w - 8)
            continue;
        bool selected = self.owner.branchSelectedTrack == self.track &&
                        self.owner.branchSelectedPoint == NSInteger(i);
        [(selected ? NSColor.whiteColor : accent) setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - 4, [self yAt:p.value] - 4, 8, 8)]
            fill];
    }
    double cursor = [self xAt:self.owner->branchCursor];
    if (cursor >= 8 && cursor <= w - 8)
        line(NSMakePoint(cursor, 8), NSMakePoint(cursor, h - 20), NSColor.whiteColor, 1);
}
- (NSInteger)hitPoint:(NSPoint)p {
    auto *c = [self curve];
    for (size_t i = 0; i < c->points.size(); ++i)
        if (hypot([self xAt:c->points[i].frame] - p.x, [self yAt:c->points[i].value] - p.y) <= 8)
            return NSInteger(i);
    return -1;
}
- (void)mouseDown:(NSEvent *)event {
    if (self.owner.branchBusy)
        return;
    if (event.modifierFlags & NSEventModifierFlagControl) {
        [self rightMouseDown:event];
        return;
    }
    [self.window makeFirstResponder:self];
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    self.dragging = [self hitPoint:p];
    if (self.dragging < 0 && event.clickCount == 2 &&
        (![self parameter] || [self parameter]->automatable)) {
        auto *c = [self curve];
        Frame frame = [self frameAt:p.x];
        c->put(frame, [self valueAt:p.y]);
        for (size_t i = 0; i < c->points.size(); ++i)
            if (c->points[i].frame == frame)
                self.dragging = i;
        [self.owner branchChanged];
    }
    if (self.owner.playing || self.owner.paused)
        [self.owner stopParallel:nil];
    self.owner->branchCursor = [self frameAt:p.x];
    self.owner.playhead = self.owner->parallelRange.begin + self.owner->branchCursor;
    [self.owner.root refreshTransport];
    [self.owner branchSelectTrack:self.track point:self.dragging];
}
- (void)mouseDragged:(NSEvent *)event {
    if (self.dragging < 0 || self.owner.branchBusy)
        return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    auto *curve = [self curve];
    if (self.dragging >= NSInteger(curve->points.size()))
        return;
    Frame lo = self.dragging ? curve->points[self.dragging - 1].frame + 1 : 0,
          hi = self.dragging + 1 < NSInteger(curve->points.size())
                   ? curve->points[self.dragging + 1].frame - 1
                   : self.owner->parallelRange.size() - 1;
    auto &point = curve->points[self.dragging];
    point.frame = std::clamp([self frameAt:p.x], lo, hi);
    point.value = [self valueAt:p.y];
    self.owner->branchCursor = point.frame;
    [self.owner branchChanged];
    [self.owner branchSelectTrack:self.track point:self.dragging];
}
- (void)mouseUp:(NSEvent *)event {
    self.dragging = -1;
}
- (void)removePoint:(id)sender {
    auto *c = [self curve];
    NSInteger i = self.owner.branchSelectedPoint;
    if (i >= 0 && i < NSInteger(c->points.size()))
        c->points.erase(c->points.begin() + i);
    [self.owner branchChanged];
    [self.owner branchSelectTrack:self.track point:-1];
}
- (void)clearPoints:(id)sender {
    auto *c = [self curve];
    c->value = c->at(self.owner->branchCursor);
    c->points.clear();
    [self.owner branchChanged];
    [self.owner branchSelectTrack:self.track point:-1];
}
- (void)rightMouseDown:(NSEvent *)event {
    if (self.owner.branchBusy)
        return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger i = [self hitPoint:p];
    [self.owner branchSelectTrack:self.track point:i];
    NSMenu *menu = [NSMenu new];
    if (i >= 0) {
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:@"删除自动化节点"
                                                      action:@selector(removePoint:)
                                               keyEquivalent:@""];
        item.target = self;
        [menu addItem:item];
    }
    NSMenuItem *clear = [[NSMenuItem alloc] initWithTitle:@"清除当前参数的自动化"
                                                   action:@selector(clearPoints:)
                                            keyEquivalent:@""];
    clear.target = self;
    [menu addItem:clear];
    [NSMenu popUpContextMenu:menu withEvent:event forView:self];
}
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == 51 || event.keyCode == 117) {
        if (!self.owner.branchBusy)
            [self removePoint:nil];
    } else if (event.keyCode == 49) {
        if (!event.isARepeat)
            [self.owner parallelAudition:nil];
    } else
        [super keyDown:event];
}
- (void)scrollWheel:(NSEvent *)event {
    if (self.owner.branchBusy)
        return;
    auto &start = self.owner->branchViewStart;
    auto &length = self.owner->branchViewLength;
    double total = self.owner->parallelRange.size();
    if ((event.modifierFlags & NSEventModifierFlagShift) ||
        std::abs(event.scrollingDeltaX) > std::abs(event.scrollingDeltaY)) {
        start = std::clamp(start + (event.scrollingDeltaX ?: event.scrollingDeltaY) * length / 600,
                           0., total - length);
    } else {
        NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
        double fraction = std::clamp((p.x - 8) / (self.bounds.size.width - 16), 0., 1.),
               anchor = start + fraction * length;
        length =
            std::clamp(length / std::pow(2., event.scrollingDeltaY *
                                                 (event.hasPreciseScrollingDeltas ? .008 : .2)),
                       std::min(total, self.owner->parallelSource.rate * .05), total);
        start = std::clamp(anchor - fraction * length, 0., total - length);
    }
    for (SKBranchTrack *row in self.owner.branchTracks)
        row.canvas.needsDisplay = YES;
}
@end

@implementation SKBranchTrack
- (instancetype)initWithOwner:(SKApp *)owner index:(NSInteger)i {
    if (self = [super initWithFrame:NSZeroRect]) {
        self.owner = owner;
        self.index = i;
        self.effect = self.parameter = -1;
        self.title = field(i == 0 ? @"A · 原声" : i == 1 ? @"B · 处理轨" : @"C · 处理轨", 16);
        self.solo =
            [NSButton checkboxWithTitle:@"Solo" target:self action:@selector(controlChanged:)];
        self.mute =
            [NSButton checkboxWithTitle:@"Mute" target:self action:@selector(controlChanged:)];
        self.gain = [[NSTextField alloc] init];
        self.gain.cell.sendsActionOnEndEditing = YES;
        self.gain.target = self;
        self.gain.action = @selector(controlChanged:);
        self.gain.toolTip = @"轨道音量：−∞ 至 +18 dB；已有音量自动化时在光标处设置节点";
        self.inserts = [[NSPopUpButton alloc] init];
        self.inserts.target = self;
        self.inserts.action = @selector(insertSelected:);
        self.automation = [[NSPopUpButton alloc] init];
        self.automation.target = self;
        self.automation.action = @selector(parameterSelected:);
        self.add = [NSButton buttonWithTitle:@"＋" target:owner action:@selector(branchInsert:)];
        self.add.tag = i;
        self.remove = [NSButton buttonWithTitle:@"−" target:owner action:@selector(branchRemove:)];
        self.remove.tag = i;
        self.bypass =
            [NSButton checkboxWithTitle:@"旁通" target:self action:@selector(controlChanged:)];
        self.canvas = [SKBranchCanvas new];
        self.canvas.owner = owner;
        self.canvas.track = i;
        self.canvas.dragging = -1;
        for (NSView *v in @[
                 self.title, self.solo, self.mute, self.gain, self.inserts, self.automation,
                 self.add, self.remove, self.bypass, self.canvas
             ])
            [self addSubview:v];
        [self refresh];
    }
    return self;
}
- (void)layout {
    [super layout];
    double h = self.bounds.size.height;
    self.title.frame = NSMakeRect(12, h - 34, 150, 25);
    self.solo.frame = NSMakeRect(153, h - 32, 58, 24);
    self.mute.frame = NSMakeRect(215, h - 32, 62, 24);
    self.gain.frame = NSMakeRect(12, h - 69, 94, 26);
    self.bypass.frame = NSMakeRect(193, h - 68, 80, 25);
    self.inserts.frame = NSMakeRect(12, h - 106, 180, 28);
    self.add.frame = NSMakeRect(195, h - 105, 37, 27);
    self.remove.frame = NSMakeRect(235, h - 105, 37, 27);
    self.automation.frame = NSMakeRect(12, h - 142, 260, 28);
    self.canvas.frame = NSMakeRect(286, 6, self.bounds.size.width - 292, h - 12);
}
- (void)drawRect:(NSRect)dirty {
    [panelColor() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:8 yRadius:8] fill];
    label(@"dB", NSMakePoint(112, self.bounds.size.height - 64), 12, secondary());
}
- (void)refresh {
    auto &t = self.owner->branchGraph.tracks[self.index];
    self.solo.state = t.solo ? NSControlStateValueOn : NSControlStateValueOff;
    self.mute.state = t.mute ? NSControlStateValueOn : NSControlStateValueOff;
    if (!self.gain.currentEditor)
        self.gain.stringValue = branchValue(t.gain.at(self.owner->branchCursor), true);
    [self.inserts removeAllItems];
    for (auto &e : t.effects)
        [self.inserts addItemWithTitle:ns(e.name)];
    if (t.effects.empty()) {
        [self.inserts addItemWithTitle:self.index == 0 ? @"原声 · 不插入效果" : @"插入 AU / VST3…"];
        self.effect = -1;
    } else {
        self.effect = std::clamp<NSInteger>(self.effect, 0, t.effects.size() - 1);
        [self.inserts selectItemAtIndex:self.effect];
    }
    self.bypass.state = self.effect >= 0 && t.effects[self.effect].bypass ? NSControlStateValueOn
                                                                          : NSControlStateValueOff;
    for (NSControl *c in @[
             self.solo, self.mute, self.gain, self.inserts, self.automation, self.add, self.remove,
             self.bypass
         ])
        c.enabled = !self.owner.branchBusy;
    self.add.enabled = self.index > 0 && !self.owner.branchBusy;
    self.remove.enabled = self.bypass.enabled = self.effect >= 0 && !self.owner.branchBusy;
    self.inserts.enabled = self.index > 0 && !t.effects.empty() && !self.owner.branchBusy;
    NSInteger count =
        1 + (self.effect >= 0 ? NSInteger(t.effects[self.effect].parameters.size()) : 0);
    if (self.automation.numberOfItems != count)
        [self rebuildParameters];
    self.canvas.needsDisplay = YES;
}
- (void)rebuildParameters {
    auto &t = self.owner->branchGraph.tracks[self.index];
    [self.automation removeAllItems];
    [self.automation addItemWithTitle:@"自动化 · 轨道音量"];
    if (self.effect >= 0 && self.effect < NSInteger(t.effects.size()))
        for (auto &p : t.effects[self.effect].parameters) {
            [self.automation addItemWithTitle:ns(p.name + (p.unit.empty() ? "" : " · " + p.unit))];
            if (!p.automatable)
                self.automation.lastItem.title =
                    [self.automation.lastItem.title stringByAppendingString:@"（静态）"];
        }
    if (self.parameter + 1 >= self.automation.numberOfItems)
        self.parameter = -1;
    [self.automation selectItemAtIndex:self.parameter + 1];
}
- (void)insertSelected:(id)sender {
    self.effect = self.inserts.indexOfSelectedItem;
    self.parameter = -1;
    [self rebuildParameters];
    [self.owner branchSelectTrack:self.index point:-1];
}
- (void)parameterSelected:(id)sender {
    self.parameter = self.automation.indexOfSelectedItem - 1;
    [self.owner branchSelectTrack:self.index point:-1];
}
- (void)controlChanged:(id)sender {
    try {
        auto &t = self.owner->branchGraph.tracks[self.index];
        if (sender == self.solo)
            t.solo = self.solo.state == NSControlStateValueOn;
        else if (sender == self.mute)
            t.mute = self.mute.state == NSControlStateValueOn;
        else if (sender == self.bypass && self.effect >= 0)
            t.effects[self.effect].bypass = self.bypass.state == NSControlStateValueOn;
        else if (sender == self.gain) {
            double v = branchNumber(self.gain.stringValue, true);
            if (v < branchSilenceDB || v > 18)
                throw std::runtime_error("轨道音量请输入 −∞ 至 +18 dB。");
            if (t.gain.points.empty())
                t.gain.value = v;
            else
                t.gain.put(self.owner->branchCursor, v);
        }
        [self.owner branchChanged];
        [self.owner branchSelectTrack:self.index point:-1];
    } catch (const std::exception &e) {
        self.owner.branchInputInvalid = YES;
        self.owner.parallelStatus.stringValue = ns(e.what());
    }
}
@end

@implementation SKBranchWorkspace
- (void)drawRect:(NSRect)dirty {
    [bg() setFill];
    fill(self.bounds);
}
- (void)layout {
    [super layout];
    double w = self.bounds.size.width, h = self.bounds.size.height;
    self.title.frame = NSMakeRect(22, h - 34, w - 44, 27);
    self.hint.frame = NSMakeRect(22, h - 57, w - 44, 21);
    self.trackScroll.frame = NSMakeRect(12, 112, w - 24, h - 170);
    double row = std::max(152., self.trackScroll.contentSize.height / 3);
    self.trackContent.frame = NSMakeRect(0, 0, self.trackScroll.contentSize.width, row * 3);
    for (int i = 0; i < 3; ++i)
        self.owner.branchTracks[i].frame =
            NSMakeRect(4, (2 - i) * row, self.trackContent.bounds.size.width - 8, row - 8);
    self.owner.branchPointLabel.frame = NSMakeRect(24, 85, w - 48, 22);
    self.owner.branchPointTime.frame = NSMakeRect(24, 53, 155, 27);
    self.owner.branchPointValue.frame = NSMakeRect(190, 53, 155, 27);
    self.owner.branchIndicator.frame = NSMakeRect(366, 65, 120, 8);
    self.owner.parallelStatus.frame = NSMakeRect(500, 54, w - 524, 27);
    self.listen.frame = NSMakeRect(20, 10, 140, 32);
    self.stop.frame = NSMakeRect(166, 10, 85, 32);
    self.cancel.frame = NSMakeRect(w - 255, 10, 120, 32);
    self.apply.frame = NSMakeRect(w - 130, 10, 110, 32);
}
@end

@implementation SKApp (Parallel)
- (void)showParallel {
    if (self.branchWorkspace)
        return;
    if (![self canEdit] || !editor.state.audio.frames())
        return;
    [self stop];
    [self flushGain];
    parallelSource = editor.state.audio;
    parallelRange = editor.effective();
    branchGraph = BranchGraph{};
    branchCursor = 0;
    branchViewStart = 0;
    branchViewLength = parallelRange.size();
    ++parallelGeneration;
    self.branchSelectedTrack = 0;
    self.branchSelectedPoint = -1;
    self.branchBusy = NO;
    self.branchInputInvalid = NO;
    [self.keyTargetPopover close];
    [self.keyCreatePopover close];
    [self.keyPiano releaseNote];
    SKBranchWorkspace *v = [SKBranchWorkspace new];
    v.owner = self;
    self.branchWorkspace = v;
    self.branchSaveTag = 0;
    [self.root addSubview:v positioned:NSWindowBelow relativeTo:self.root.busyOverlay];
    v.trackScroll = [[NSScrollView alloc] init];
    v.trackScroll.hasVerticalScroller = YES;
    v.trackScroll.autohidesScrollers = YES;
    v.trackScroll.drawsBackground = NO;
    v.trackContent = [NSView new];
    v.trackScroll.documentView = v.trackContent;
    [v addSubview:v.trackScroll];
    v.title = field(@"分路处理 · A 原声 / B、C 效果轨", 20);
    v.hint = field(@"双击曲线加点 · 拖动调整 · 右键删点 · 滚轮缩放 · Shift 横移     B、C "
                   @"默认静音，插入效果后可取消 Mute",
                   11);
    v.hint.textColor = secondary();
    [v addSubview:v.title];
    [v addSubview:v.hint];
    self.branchTracks = [NSMutableArray array];
    for (int i = 0; i < 3; ++i) {
        SKBranchTrack *row = [[SKBranchTrack alloc] initWithOwner:self index:i];
        [self.branchTracks addObject:row];
        [v.trackContent addSubview:row];
    }
    self.branchPointLabel = field(@"轨道音量 · 时间（秒） / 数值（dB）", 12);
    self.branchPointTime = [[NSTextField alloc] init];
    self.branchPointValue = [[NSTextField alloc] init];
    for (NSTextField *f in @[ self.branchPointTime, self.branchPointValue ]) {
        f.cell.sendsActionOnEndEditing = YES;
        f.target = self;
        f.action = @selector(branchPointChanged:);
    }
    self.parallelStatus = field(@"试听不修改音频；应用后可一次撤销", 11);
    self.branchIndicator = [[NSProgressIndicator alloc] init];
    self.branchIndicator.indeterminate = NO;
    self.branchIndicator.minValue = 0;
    self.branchIndicator.maxValue = 1;
    v.listen =
        [NSButton buttonWithTitle:@"从光标试听" target:self action:@selector(parallelAudition:)];
    v.stop = [NSButton buttonWithTitle:@"停止" target:self action:@selector(stopParallel:)];
    v.cancel =
        [NSButton buttonWithTitle:@"取消并返回" target:self action:@selector(cancelParallel:)];
    v.apply =
        [NSButton buttonWithTitle:@"应用并返回" target:self action:@selector(parallelApplyAction:)];
    self.parallelApply = v.apply;
    self.parallelStop = v.stop;
    self.parallelAuditions = [NSMutableArray arrayWithObject:v.listen];
    for (NSView *view in @[
             self.branchPointLabel, self.branchPointTime, self.branchPointValue,
             self.parallelStatus, self.branchIndicator, v.listen, v.stop, v.cancel, v.apply
         ])
        [v addSubview:view];
    self.status = @"分路模式 · 应用或保存后返回波形；取消保留原音频";
    self.panelOpen = YES;
    [self refresh];
    [self branchSelectTrack:0 point:-1];
    [self.root layoutSubtreeIfNeeded];
    [v.trackScroll.contentView
        scrollToPoint:NSMakePoint(0, std::max(0., v.trackContent.bounds.size.height -
                                                      v.trackScroll.contentSize.height))];
    [v.trackScroll reflectScrolledClipView:v.trackScroll.contentView];
    self.playhead = parallelRange.begin;
    [self.window makeFirstResponder:((SKBranchTrack *)self.branchTracks[0]).canvas];
}
- (void)branchSelectTrack:(NSInteger)track point:(NSInteger)point {
    self.branchSelectedTrack = track;
    self.branchSelectedPoint = point;
    SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[track];
    auto *curve = [row.canvas curve];
    bool valid = point >= 0 && point < NSInteger(curve->points.size());
    Frame f = valid ? curve->points[point].frame : branchCursor;
    double value = valid ? curve->points[point].value : curve->at(f);
    auto *parameter = [row.canvas parameter];
    self.branchPointLabel.stringValue = [NSString
        stringWithFormat:@"%@ · %@%@ · 时间（原音频秒） / 数值%@", row.title.stringValue,
                         parameter ? ns(parameter->name) : @"轨道音量",
                         valid                   ? @" · 已选节点"
                         : curve->points.empty() ? @" · 基值"
                                                 : @" · 光标位置",
                         parameter ? ns("（" + parameter->unit + "）") : @"（dB，−∞ 至 +18）"];
    if (!self.branchPointTime.currentEditor)
        self.branchPointTime.stringValue =
            [NSString stringWithFormat:@"%.6f", (f + parallelRange.begin) / parallelSource.rate];
    if (!self.branchPointValue.currentEditor)
        self.branchPointValue.stringValue = branchValue(value, !parameter);
    for (SKBranchTrack *r in self.branchTracks) {
        r.canvas.needsDisplay = YES;
        if (!r.gain.currentEditor)
            r.gain.stringValue =
                branchValue(branchGraph.tracks[r.index].gain.at(branchCursor), true);
    }
}
- (void)branchPointChanged:(id)sender {
    if (self.branchBusy)
        return;
    try {
        SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[self.branchSelectedTrack];
        auto *curve = [row.canvas curve];
        double seconds = branchNumber(self.branchPointTime.stringValue, false),
               value = branchNumber(self.branchPointValue.stringValue,
                                    [row.canvas parameter] == nullptr);
        Frame f = llround(seconds * parallelSource.rate) - parallelRange.begin;
        if (f < 0 || f >= parallelRange.size() || value < [row.canvas minimum] ||
            value > [row.canvas maximum])
            throw std::runtime_error("节点时间或数值超出当前范围。");
        if ([row.canvas parameter] && [row.canvas parameter]->discrete)
            value = std::round(value);
        NSInteger selected = self.branchSelectedPoint;
        if ([row.canvas parameter] && ![row.canvas parameter]->automatable) {
            curve->points.clear();
            curve->value = value;
        } else if (selected >= 0 && selected < NSInteger(curve->points.size())) {
            curve->points.erase(curve->points.begin() + selected);
            curve->put(f, value);
        } else if (curve->points.empty() && sender == self.branchPointValue)
            curve->value = value;
        else
            curve->put(f, value);
        branchCursor = f;
        NSInteger next = -1;
        for (size_t i = 0; i < curve->points.size(); ++i)
            if (curve->points[i].frame == f)
                next = i;
        [self branchChanged];
        [self branchSelectTrack:self.branchSelectedTrack point:next];
    } catch (const std::exception &e) {
        self.branchInputInvalid = YES;
        self.parallelStatus.stringValue = ns(e.what());
    }
}
- (void)branchChanged {
    self.branchInputInvalid = NO;
    if (self.previewing)
        [self stop];
    self.parallelStatus.stringValue = @"参数已修改 · 可试听后应用";
    for (SKBranchTrack *row in self.branchTracks)
        [row refresh];
}
- (void)setParallelControlsEnabled:(BOOL)enabled {
    self.branchBusy = !enabled;
    for (SKBranchTrack *row in self.branchTracks)
        [row refresh];
    self.parallelApply.enabled = enabled;
    self.parallelAuditions[0].enabled = enabled;
    self.branchPointTime.enabled = self.branchPointValue.enabled = enabled;
    [self.root refresh];
}
- (void)refreshParallelMeters {
    if (!self.branchWorkspace)
        return;
    if (parallelProgress)
        self.branchIndicator.doubleValue = parallelProgress->load();
    if (self.previewing && self.playing) {
        branchCursor =
            std::clamp<Frame>(self.playhead - parallelRange.begin, 0, parallelRange.size() - 1);
        for (SKBranchTrack *r in self.branchTracks)
            r.canvas.needsDisplay = YES;
    }
}
- (void)branchInsert:(id)sender {
    NSInteger track = [sender tag];
    if (self.branchBusy || track < 1 || track > 2)
        return;
    NSMutableArray *choices = [NSMutableArray array];
    for (NSDictionary *p in self.installedPlugins)
        if ([p[@"format"] isEqual:@"VST3"] ||
            ([p[@"format"] isEqual:@"AU"] &&
             ([p[@"identifier"] hasPrefix:@"aufx/"] || [p[@"identifier"] hasPrefix:@"aumf/"])))
            [choices addObject:p];
    if (!choices.count) {
        self.parallelStatus.stringValue = @"正在读取插件列表，请稍后再点＋";
        [self refreshPlugins:nil];
        return;
    }
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"插入音频效果器";
    alert.informativeText = @"输入名称可快速定位。AU 与 VST3 效果器插入当前处理轨。";
    NSComboBox *picker = [[NSComboBox alloc] initWithFrame:NSMakeRect(0, 0, 420, 28)];
    picker.completes = YES;
    picker.numberOfVisibleItems = 14;
    for (NSDictionary *p in choices)
        [picker addItemWithObjectValue:[NSString
                                           stringWithFormat:@"%@ · %@", p[@"name"], p[@"format"]]];
    [picker selectItemAtIndex:0];
    alert.accessoryView = picker;
    [alert addButtonWithTitle:@"插入"];
    [alert addButtonWithTitle:@"取消"];
    if ([alert runModal] != NSAlertFirstButtonReturn)
        return;
    NSInteger index = [picker indexOfItemWithObjectValue:picker.stringValue];
    if (index < 0 || index >= choices.count) {
        self.parallelStatus.stringValue = @"请从已安装列表选择插件";
        return;
    }
    NSDictionary *p = choices[index];
    HostedEffect effect;
    effect.name = str(p[@"name"]);
    effect.format = str(p[@"format"]);
    effect.path = str(p[@"path"]);
    if (effect.format == "AU")
        effect.identifier = str(p[@"identifier"]);
    [self probeBranchEffect:effect track:track];
}
- (void)probeBranchEffect:(HostedEffect)effect track:(NSInteger)track {
    [self stop];
    [self setParallelControlsEnabled:NO];
    self.parallelStatus.stringValue = @"正在加载效果器…";
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    parallelCancellation = cancel;
    uint64_t token = ++parallelGeneration;
    auto effects = std::make_shared<std::vector<HostedEffect>>();
    NSDictionary *request = @{
        @"operation" : @"inspect",
        @"effect" : effectJSON(effect),
        @"rate" : @(parallelSource.rate),
        @"channels" : @(parallelSource.channels)
    };
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                auto result = pluginJob(request, {}, {}, [cancel] { return cancel->load(); });
                for (NSDictionary *d in result.metadata[@"effects"])
                    effects->push_back(effectFromJSON(d));
            } catch (const std::exception &e) {
                error = ns(e.what());
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token != self->parallelGeneration || !self.branchWorkspace)
                    return;
                self->parallelCancellation.reset();
                [self setParallelControlsEnabled:YES];
                if (error) {
                    self.parallelStatus.stringValue = error;
                    return;
                }
                if (effects->empty()) {
                    self.parallelStatus.stringValue = @"该文件没有可用音频效果器";
                    return;
                }
                if (effect.format == "VST3" && effect.identifier.empty()) {
                    NSInteger choice = 0;
                    if (effects->size() > 1) {
                        NSAlert *a = [NSAlert new];
                        a.messageText = @"选择插件中的效果器";
                        NSPopUpButton *p =
                            [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 400, 28)];
                        for (auto &e : *effects)
                            [p addItemWithTitle:ns(e.name)];
                        a.accessoryView = p;
                        [a addButtonWithTitle:@"插入"];
                        [a addButtonWithTitle:@"取消"];
                        if ([a runModal] != NSAlertFirstButtonReturn)
                            return;
                        choice = p.indexOfSelectedItem;
                    }
                    [self probeBranchEffect:(*effects)[choice] track:track];
                    return;
                }
                self->branchGraph.tracks[track].effects.push_back(effects->front());
                SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[track];
                row.effect = self->branchGraph.tracks[track].effects.size() - 1;
                row.parameter = -1;
                [self branchChanged];
                [self branchSelectTrack:track point:-1];
                self.parallelStatus.stringValue = @"效果器已插入 · 取消轨道 Mute 后可听到处理声";
            });
        }
    });
}
- (void)branchRemove:(id)sender {
    NSInteger track = [sender tag];
    if (self.branchBusy || track < 1 || track > 2)
        return;
    SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[track];
    auto &effects = branchGraph.tracks[track].effects;
    if (row.effect >= 0 && row.effect < NSInteger(effects.size()))
        effects.erase(effects.begin() + row.effect);
    row.parameter = -1;
    [self branchChanged];
    [self branchSelectTrack:track point:-1];
}
- (void)parallelAudition:(id)sender {
    if ((self.playing || self.paused) && self.previewing) {
        [self stopParallel:nil];
        return;
    }
    [self renderBranchesApply:NO];
}
- (void)branchTransport:(NSInteger)tag {
    if (!self.branchWorkspace)
        return;
    if (tag == 31 || (tag == 30 && (self.branchBusy || self.playing || self.paused))) {
        [self stopParallel:nil];
    } else if (!self.branchBusy) {
        if (tag == 30)
            [self parallelAudition:nil];
        else if (tag == 35) {
            if (self.playing) {
                [self.player pause];
                self.playing = NO;
                self.paused = YES;
            } else if (self.paused) {
                [self.player play];
                self.playing = YES;
                self.paused = NO;
            }
        } else if (tag == 37) {
            [self stopParallel:nil];
            branchCursor = 0;
            self.playhead = parallelRange.begin;
            [self branchSelectTrack:self.branchSelectedTrack point:-1];
        }
    }
    [self.root refreshTransport];
}
- (void)parallelApplyAction:(id)sender {
    self.branchSaveTag = 0;
    [self renderBranchesApply:YES];
}
- (void)renderBranchesApply:(BOOL)apply {
    if (!self.branchWorkspace || self.branchBusy)
        return;
    [self.window makeFirstResponder:nil];
    if (self.branchInputInvalid)
        return;
    [self stop];
    [self setParallelControlsEnabled:NO];
    self.parallelStatus.stringValue = apply ? @"正在处理三轨…" : @"正在准备三轨试听…";
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto progress = std::make_shared<std::atomic<double>>(0);
    parallelCancellation = cancel;
    parallelProgress = progress;
    uint64_t token = ++parallelGeneration;
    Document originalAudio = parallelSource;
    Range range = parallelRange;
    Frame cursor = branchCursor;
    auto output = std::make_shared<Document>();
    NSDictionary *request = @{
        @"operation" : @"render",
        @"rate" : @(originalAudio.rate),
        @"channels" : @(originalAudio.channels),
        @"frames" : @(range.size()),
        @"graph" : graphJSON(branchGraph)
    };
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                auto input = originalAudio.samples(range);
                auto job = pluginJob(
                    request, input, [progress](double p) { progress->store(p); },
                    [cancel] { return cancel->load(); });
                if (job.audio == input) {
                    *output = originalAudio;
                } else {
                    Frame fade =
                        std::min<Frame>(llround(originalAudio.rate * .015), range.size() / 2);
                    for (Frame f = 0; f < range.size(); ++f) {
                        if (f % 4096 == 0 && cancel->load())
                            throw std::runtime_error("分路处理已取消。");
                        double mix = 1;
                        Frame edge = fade;
                        if (range.begin > 0 && f < fade)
                            edge = f;
                        if (range.end < originalAudio.frames() && f >= range.size() - fade)
                            edge = std::min(edge, range.size() - 1 - f);
                        if (edge < fade)
                            mix = fade > 1
                                      ? .5 - .5 * std::cos(3.141592653589793 * edge / (fade - 1))
                                      : 0;
                        for (int c = 0; c < originalAudio.channels; ++c) {
                            auto i = size_t(f) * originalAudio.channels + c;
                            job.audio[i] = float(input[i] * (1 - mix) + job.audio[i] * mix);
                        }
                    }
                    auto clip = Document::from(originalAudio.rate, originalAudio.channels,
                                               std::move(job.audio));
                    *output = originalAudio.replace(range, clip.pieces);
                    output->markers = originalAudio.markers;
                }
            } catch (const std::exception &e) {
                error = ns(e.what());
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token != self->parallelGeneration || !self.branchWorkspace)
                    return;
                self->parallelCancellation.reset();
                self->parallelProgress.reset();
                [self setParallelControlsEnabled:YES];
                if (error) {
                    self.parallelStatus.stringValue = error;
                    return;
                }
                self.branchIndicator.doubleValue = 1;
                if (apply) {
                    if (output->revision != self->parallelSource.revision)
                        self->editor.commit(*output, range, "三轨分路处理");
                    NSInteger saveTag = self.branchSaveTag;
                    [self cancelParallel:nil];
                    self.status = @"三轨分路已应用 · ⌘Z 可一次撤销";
                    [self refresh];
                    if (saveTag)
                        [self command:@(saveTag)];
                } else {
                    [self playFrom:range.begin + cursor
                              range:range
                           document:*output
                            preview:YES
                        pendingKeys:NO];
                    self.parallelStatus.stringValue = @"正在试听三轨混合 · 未修改原音频";
                }
            });
        }
    });
}
- (void)stopParallel:(id)sender {
    if (parallelCancellation)
        parallelCancellation->store(true);
    if (self.branchBusy) {
        ++parallelGeneration;
        parallelCancellation.reset();
        parallelProgress.reset();
        [self setParallelControlsEnabled:YES];
    }
    [self stop];
    self.playhead = parallelRange.begin + branchCursor;
    self.branchSaveTag = 0;
    self.parallelStatus.stringValue = @"试听已停止 · 尚未应用";
    [self.root refreshTransport];
}
- (void)cancelParallel:(id)sender {
    if (!self.branchWorkspace)
        return;
    [self stopParallel:nil];
    ++parallelGeneration;
    [self.window makeFirstResponder:nil];
    [self.branchWorkspace removeFromSuperview];
    self.branchWorkspace = nil;
    self.branchTracks = nil;
    self.branchSaveTag = 0;
    parallelSource = Document();
    self.panelOpen = NO;
    [self refresh];
    [self.window makeFirstResponder:self.root.wave];
}
@end
