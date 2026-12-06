#include "BranchPreset.hpp"
@interface SKBranchCanvas : NSView {
    double gainDragStartY, gainDragStartDB;
}
@property(weak) SKApp *owner;
@property NSInteger track, dragging;
@property NSTrackingArea *automationTracking;
- (void)automationCursor:(NSEventModifierFlags)flags;
- (AutomationCurve *)curve;
- (double)minimum;
- (double)maximum;
- (Frame)frameAt:(double)x;
@end
@interface SKBranchMeter : NSView
@property float level;
@end
@implementation SKBranchMeter
- (void)drawRect:(NSRect)rect {
    [color(.25, .28, .30) setFill]; fill(self.bounds);
    double db = self.level > 0 ? 20 * log10(self.level) : -60;
    double height = self.bounds.size.height * std::clamp((db + 60) / 60, 0., 1.);
    [(self.level >= 1 ? NSColor.systemRedColor : self.level > .707 ? NSColor.systemYellowColor : mint()) setFill];
    fill(NSMakeRect(0, 0, self.bounds.size.width, height));
}
@end
@interface SKBranchTrack : NSView
@property(weak) SKApp *owner;
@property NSInteger index, effect, parameter;
@property NSTextField *title, *gain;
@property NSButton *solo, *mute, *add, *remove, *bypass;
@property NSButton *edit, *bake;
@property NSSlider *fader;
@property SKBranchMeter *meter;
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
@property NSButton *savePreset;
@property NSPopUpButton *loadPreset;
@property NSScrollView *trackScroll;
@property NSView *trackContent;
@end

static NSImage *branchEditorGlyph() {
    static NSImage *glyph;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        glyph = [NSImage imageWithSize:NSMakeSize(22, 22)
                               flipped:NO
                        drawingHandler:^BOOL(NSRect rect) {
                            NSAffineTransform *t = [NSAffineTransform transform];
                            [t translateXBy:11 yBy:11];
                            [t rotateByDegrees:35];
                            [t concat];
                            NSDictionary *style = @{
                                NSFontAttributeName : [NSFont boldSystemFontOfSize:16],
                                NSForegroundColorAttributeName : NSColor.blackColor
                            };
                            NSSize size = [@"e" sizeWithAttributes:style];
                            [@"e" drawAtPoint:NSMakePoint(-size.width / 2, -size.height / 2)
                                withAttributes:style];
                            return YES;
                        }];
        [glyph setTemplate:YES];
    });
    return glyph;
}
static NSButton *branchEditorButton(SKApp *owner, NSInteger bus) {
    NSButton *button = [NSButton buttonWithImage:branchEditorGlyph()
                                          target:owner
                                          action:@selector(branchEdit:)];
    button.bezelStyle = NSBezelStyleRegularSquare;
    button.tag = bus;
    button.toolTip = @"编辑所选效果器";
    [button setAccessibilityLabel:button.toolTip];
    return button;
}
@interface SKBranchFader : NSSlider
@end
@implementation SKBranchFader
- (void)scrollWheel:(NSEvent *)event {
    if (!self.enabled)
        return;
    double amount = (event.modifierFlags & NSEventModifierFlagShift) ? .1 : 1.;
    double db = faderDBAtPosition(self.doubleValue);
    if (event.scrollingDeltaY != 0)
        self.doubleValue = faderPosition(db + (event.scrollingDeltaY > 0 ? amount : -amount));
    [self sendAction:self.action to:self.target];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.clickCount == 2 && self.enabled) {
        self.doubleValue = .5;
        [self sendAction:self.action to:self.target];
    } else
        [super mouseDown:event];
}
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
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.automationTracking) [self removeTrackingArea:self.automationTracking];
    self.automationTracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingCursorUpdate |
                NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
        owner:self userInfo:nil];
    [self addTrackingArea:self.automationTracking];
}
- (void)mouseEntered:(NSEvent *)e { [self mouseMoved:e]; }
- (void)mouseMoved:(NSEvent *)e {
    [self automationCursor:e.modifierFlags at:[self convertPoint:e.locationInWindow fromView:nil]];
}
- (void)cursorUpdate:(NSEvent *)e { [self mouseMoved:e]; }
- (void)flagsChanged:(NSEvent *)e { [self automationCursor:e.modifierFlags]; }
- (void)mouseExited:(NSEvent *)e { [NSCursor.arrowCursor set]; }
- (void)automationCursor:(NSEventModifierFlags)flags {
    [self automationCursor:flags at:[self convertPoint:self.window.mouseLocationOutsideOfEventStream
                                            fromView:nil]];
}
- (void)automationCursor:(NSEventModifierFlags)flags at:(NSPoint)p {
    if (flags & NSEventModifierFlagOption) [automationEraserCursor() set];
    else if (self.owner.branchBusy || self.track >= (NSInteger)self.owner.branchTracks.count)
        [NSCursor.arrowCursor set];
    else if ([self hitPoint:p] >= 0) [NSCursor.openHandCursor set];
    else if ([self onEditableLine:p]) [automationPencilCursor() set];
    else [NSCursor.arrowCursor set];
}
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
    return [self parameter] ? [self parameter]->maximum : branchFaderMaxDB;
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
    double position = [self parameter] ? (v - [self minimum]) / ([self maximum] - [self minimum])
                                       : faderPosition(v);
    return 18 + position * (self.bounds.size.height - 44);
}
- (double)valueAt:(double)y {
    double position = std::clamp((y - 18) / (self.bounds.size.height - 44), 0., 1.);
    double v = [self parameter] ? [self minimum] + position * ([self maximum] - [self minimum])
                                : faderDBAtPosition(position);
    if ([self parameter] && [self parameter]->discrete)
        v = std::round(v);
    return v;
}
- (void)drawRect:(NSRect)rect {
    [color(.075, .095, .11) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:6 yRadius:6] fill];
    auto &base = self.owner->branchBases[self.track];
    const auto &source = base ? *base : self.owner->parallelSource;
    auto range = self.owner->parallelRange;
    NSColor *accent = self.track == 0   ? mint()
                      : self.track == 1 ? NSColor.systemBlueColor
                                        : NSColor.systemOrangeColor;
    double w = self.bounds.size.width, h = self.bounds.size.height, mid = (h - 18) / 2;
    NSBezierPath *wave = [NSBezierPath bezierPath];
    for (int x = 8; x < w - 8; ++x) {
        Frame a = [self frameAt:x] + range.begin,
              b = std::min(range.end, std::max(a + 1, [self frameAt:x + 1] + range.begin));
        const auto &track = self.owner->branchGraph.tracks[self.track];
        auto peak = volumePeak(source, {a, b}, 0, track.gain, range.begin, track.faderDB);
        if (source.channels > 1)
            peak.add(volumePeak(source, {a, b}, 1, track.gain, range.begin, track.faderDB));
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
    return automationPointHit(*[self curve], [self frameAt:p.x - 8], p, [&](const auto &point) {
        return NSMakePoint([self xAt:point.frame], [self yAt:point.value]);
    });
}
- (BOOL)onEditableLine:(NSPoint)p {
    auto *param = [self parameter];
    return (!param || param->automatable) && p.x >= 8 && p.x <= self.bounds.size.width - 8 &&
           std::abs([self yAt:[self curve]->at([self frameAt:p.x])] - p.y) <= 6;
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
    if (event.modifierFlags & NSEventModifierFlagOption) {
        if (self.dragging >= 0) {
            [self.owner branchSelectTrack:self.track point:self.dragging];
            [self removePoint:nil];
        }
        self.dragging = -1;
        return;
    }
    bool onLine = [self onEditableLine:p];
    if (self.dragging < 0 && (onLine || event.clickCount == 2) &&
        (![self parameter] || [self parameter]->automatable)) {
        auto *c = [self curve];
        Frame frame = [self frameAt:p.x];
        double value = onLine ? c->at(frame) : [self valueAt:p.y];
        c->put(frame, [self parameter] ? value : std::min(value, branchFaderMaxDB));
        for (size_t i = 0; i < c->points.size(); ++i)
            if (c->points[i].frame == frame)
                self.dragging = i;
        if ([self parameter])
            [self.owner branchEffectsChanged];
        else
            [self.owner branchChanged];
    }
    if (self.dragging >= 0 && ![self parameter]) {
        gainDragStartY = p.y;
        gainDragStartDB = [self curve]->points[self.dragging].value;
    }
    if (self.dragging < 0) {
        [self.owner seekBranch:[self frameAt:p.x]];
    } else if (!self.owner.playing && !self.owner.paused) {
        self.owner->branchCursor = [self frameAt:p.x];
        self.owner.playhead = self.owner->parallelRange.begin + self.owner->branchCursor;
    }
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
    if ([self parameter]) {
        point.value = [self valueAt:p.y];
    } else {
        const double dy = p.y - gainDragStartY;
        point.value = dy == 0 ? gainDragStartDB : [self valueAt:[self yAt:gainDragStartDB] + dy];
    }
    if (!self.owner.playing && !self.owner.paused) self.owner->branchCursor = point.frame;
    if ([self parameter])
        [self.owner branchEffectsChanged];
    else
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
    if ([self parameter])
        [self.owner branchEffectsChanged];
    else
        [self.owner branchChanged];
    [self.owner branchSelectTrack:self.track point:-1];
}
- (void)clearPoints:(id)sender {
    auto *c = [self curve];
    c->value = c->at(self.owner->branchCursor);
    c->points.clear();
    if ([self parameter])
        [self.owner branchEffectsChanged];
    else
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
        [self.owner zoomBranchBy:std::pow(2., event.scrollingDeltaY *
                                                  (event.hasPreciseScrollingDeltas ? .008 : .2))
                          anchor:anchor];
        return;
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
        self.gain.toolTip = @"轨道推子：−∞ 至 +12 dB；独立于音量补偿线，随分路预制保存";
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
        self.edit = branchEditorButton(owner,i);
        self.bake = [NSButton buttonWithTitle:@"应用效果组" target:owner action:@selector(bakeBranchTrack:)];
        self.bake.tag = i;
        self.bake.toolTip = @"将启用的插件写入本轨波形，完成后清空插入栏，可继续叠加处理。";
        self.fader = [[SKBranchFader alloc] init];
        self.fader.minValue = 0;
        self.fader.maxValue = 1;
        self.fader.doubleValue = .5;
        self.fader.continuous = YES;
        self.fader.vertical = YES;
        self.fader.numberOfTickMarks = 3;
        self.fader.target = self;
        self.fader.action = @selector(controlChanged:);
        self.fader.toolTip = @"轨道推子 · 中间 0 dB · 双击归零 · 滚轮调节，Shift 精调";
        self.meter = [SKBranchMeter new];
        self.meter.toolTip = @"轨道输出电平 · 效果器、补偿线、推子和 Mute/Solo 之后";
        self.canvas = [SKBranchCanvas new];
        self.canvas.owner = owner;
        self.canvas.track = i;
        self.canvas.dragging = -1;
        for (NSView *v in @[
                 self.title, self.solo, self.mute, self.gain, self.inserts, self.automation,
                 self.add, self.remove, self.bypass, self.edit, self.bake, self.fader, self.meter, self.canvas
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
    self.inserts.frame = NSMakeRect(12, h - 106, 150, 28);
    self.add.frame = NSMakeRect(166, h - 105, 31, 27);
    self.remove.frame = NSMakeRect(199, h - 105, 31, 27);
    self.edit.frame = NSMakeRect(239, h - 104, 25, 25);
    self.automation.frame = NSMakeRect(12, h - 142, 260, 28);
    self.bake.frame = NSMakeRect(12, 7, 120, 27);
    self.fader.frame = NSMakeRect(286, 22, 28, h - 40);
    self.meter.frame = NSMakeRect(330, 22, 2 / std::max(1., self.window.backingScaleFactor), h - 40);
    self.canvas.frame = NSMakeRect(336, 6, self.bounds.size.width - 342, h - 12);
}
- (void)drawRect:(NSRect)dirty {
    [panelColor() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:8 yRadius:8] fill];
    label(@"dB", NSMakePoint(112, self.bounds.size.height - 64), 12, secondary());
    label(@"+12", NSMakePoint(308, self.bounds.size.height - 22), 8, secondary());
    label(@"0", NSMakePoint(314, self.bounds.size.height / 2), 9, secondary());
    label(@"−∞", NSMakePoint(308, 14), 9, secondary());
}
- (void)refresh {
    auto &t = self.owner->branchGraph.tracks[self.index];
    if (self.index == 0) self.title.stringValue = self.owner->branchBases[0] ? @"A · 已写入效果" : @"A · 原声轨";
    self.solo.state = t.solo ? NSControlStateValueOn : NSControlStateValueOff;
    self.mute.state = t.mute ? NSControlStateValueOn : NSControlStateValueOff;
    if (!self.gain.currentEditor)
        self.gain.stringValue = branchValue(t.faderDB, true);
    self.fader.doubleValue = faderPosition(t.faderDB);
    [self.inserts removeAllItems];
    for (size_t i=0;i<t.effects.size();++i)
        [self.inserts addItemWithTitle:[NSString stringWithFormat:@"%zu · %@",i+1,ns(t.effects[i].name)]];
    if (t.effects.empty()) {
        [self.inserts addItemWithTitle:@"插入 AU / VST3…"];
        self.effect = -1;
    } else {
        self.effect = std::clamp<NSInteger>(self.effect, 0, t.effects.size() - 1);
        [self.inserts selectItemAtIndex:self.effect];
    }
    self.bypass.state = self.effect >= 0 && t.effects[self.effect].bypass ? NSControlStateValueOn
                                                                          : NSControlStateValueOff;
    for (NSControl *c in @[
             self.solo, self.mute, self.gain, self.inserts, self.automation, self.add, self.remove,
             self.bypass, self.edit, self.fader
         ])
        c.enabled = !self.owner.branchBusy;
    self.add.enabled = !self.owner.branchBusy;
    self.bake.enabled = !self.owner.branchBusy && !t.effects.empty();
    self.remove.enabled = self.bypass.enabled = self.effect >= 0 && !self.owner.branchBusy;
    self.edit.enabled = self.effect >= 0 && !self.owner.branchBusy;
    self.inserts.enabled = !t.effects.empty() && !self.owner.branchBusy;
    NSInteger count =
        1 + (self.effect >= 0 ? NSInteger(t.effects[self.effect].parameters.size()) : 0);
    if (self.automation.numberOfItems != count)
        [self rebuildParameters];
    self.canvas.needsDisplay = YES;
}
- (void)rebuildParameters {
    auto &t = self.owner->branchGraph.tracks[self.index];
    [self.automation removeAllItems];
    [self.automation addItemWithTitle:@"音量补偿线"];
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
        if (sender == self.solo) {
            t.setSolo(self.solo.state == NSControlStateValueOn);
        } else if (sender == self.mute) {
            t.setMute(self.mute.state == NSControlStateValueOn);
        } else if (sender == self.bypass && self.effect >= 0)
            t.effects[self.effect].bypass = self.bypass.state == NSControlStateValueOn;
        else if (sender == self.gain || sender == self.fader) {
            double v = sender == self.fader ? faderDBAtPosition(self.fader.doubleValue)
                                            : branchNumber(self.gain.stringValue, true);
            if (v < branchSilenceDB || v > branchFaderMaxDB)
                throw std::runtime_error("轨道音量请输入 −∞ 至 +12 dB。");
            t.faderDB = v;
        }
        if (sender == self.bypass)
            [self.owner branchEffectsChanged];
        else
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
    self.title.frame = NSMakeRect(22, h - 34, w - 390, 27);
    self.savePreset.frame = NSMakeRect(w - 354, h - 37, 138, 30);
    self.loadPreset.frame = NSMakeRect(w - 211, h - 37, 190, 30);
    self.hint.frame = NSMakeRect(22, h - 57, w - 44, 21);
    self.trackScroll.frame = NSMakeRect(12, 112, w - 24, h - 170);
    double row = std::max(192., self.trackScroll.contentSize.height / 3);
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
- (void)zoomBranchBy:(double)factor anchor:(double)anchor {
    double total = parallelRange.size();
    if (total <= 0 || branchViewLength <= 0) return;
    double fraction = std::clamp((anchor - branchViewStart) / branchViewLength, 0., 1.);
    branchViewLength = std::clamp(branchViewLength / factor,
                                  std::min(total, parallelSource.rate * .05), total);
    branchViewStart = std::clamp(anchor - fraction * branchViewLength, 0., total - branchViewLength);
    for (SKBranchTrack *row in self.branchTracks)
        row.canvas.needsDisplay = YES;
}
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
    branchBases = {};
    branchTracksAudio = {};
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
    v.title = field(@"分路处理", 20);
    v.savePreset =
        [NSButton buttonWithTitle:@"保存分路预制" target:self action:@selector(branchSavePreset:)];
    v.loadPreset=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:YES];
    v.loadPreset.toolTip=@"选择分路预制即可载入";
    [self refreshPresetList];
    [v addSubview:v.savePreset];
    [v addSubview:v.loadPreset];
    v.hint = field(@"单击曲线加点 · 拖动调整 · ⌥点击删点 · 滚轮缩放 · Shift 横移     B、C "
                   @"默认静音，插入效果后可取消 Mute",
                   11);
    v.hint.textColor = secondary();
    [v addSubview:v.title];
    [v addSubview:v.hint];
    self.branchMasterRack = [NSView new];
    NSTextField *masterTitle = field(@"Master", 12);
    masterTitle.frame = NSMakeRect(4, 34, 45, 20);
    self.branchMasterEdit=branchEditorButton(self,3);
    self.branchMasterEdit.frame=NSMakeRect(49,34,23,23);
    [self.branchMasterRack addSubview:self.branchMasterEdit];
    self.branchMasterAdd = [NSButton buttonWithTitle:@"＋" target:self action:@selector(branchInsert:)];
    self.branchMasterAdd.tag = 3;
    self.branchMasterAdd.frame = NSMakeRect(74, 33, 29, 25);
    self.branchMasterAdd.toolTip = @"在三轨混合之后插入效果器";
    self.branchMasterMenu = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(3, 5, 100, 26) pullsDown:YES];
    [self.branchMasterRack addSubview:masterTitle];
    [self.branchMasterRack addSubview:self.branchMasterAdd];
    [self.branchMasterRack addSubview:self.branchMasterMenu];
    [self.root addSubview:self.branchMasterRack positioned:NSWindowBelow relativeTo:self.root.busyOverlay];
    [self refreshMasterRack];
    self.branchTracks = [NSMutableArray array];
    for (int i = 0; i < 3; ++i) {
        SKBranchTrack *row = [[SKBranchTrack alloc] initWithOwner:self index:i];
        [self.branchTracks addObject:row];
        [v.trackContent addSubview:row];
    }
    self.branchPointLabel = field(@"音量补偿 · 时间（秒） / 数值（dB）", 12);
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
                         parameter ? ns(parameter->name) : @"音量补偿",
                         valid                   ? @" · 已选节点"
                         : curve->points.empty() ? @" · 基值"
                                                 : @" · 光标位置",
                         parameter ? ns("（" + parameter->unit + "）") : @"（dB，−∞ 至 +12）"];
    if (!self.branchPointTime.currentEditor)
        self.branchPointTime.stringValue =
            [NSString stringWithFormat:@"%.6f", (f + parallelRange.begin) / parallelSource.rate];
    if (!self.branchPointValue.currentEditor)
        self.branchPointValue.stringValue = branchValue(value, !parameter);
    for (SKBranchTrack *r in self.branchTracks) {
        r.canvas.needsDisplay = YES;
        if (!r.gain.currentEditor)
            r.gain.stringValue =
                branchValue(branchGraph.tracks[r.index].faderDB, true);
        r.fader.doubleValue = faderPosition(branchGraph.tracks[r.index].faderDB);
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
        NSInteger selected = self.branchSelectedPoint;
        // A time-only edit keeps the original precision, including legacy boosts above +12 dB.
        bool moveOnly = sender == self.branchPointTime && selected >= 0 &&
                        selected < NSInteger(curve->points.size()) &&
                        [self.branchPointValue.stringValue isEqualToString:
                            branchValue(curve->points[selected].value, [row.canvas parameter] == nullptr)];
        if (moveOnly) value = curve->points[selected].value;
        if (f < 0 || f >= parallelRange.size() || (!moveOnly &&
            (value < [row.canvas minimum] || value > [row.canvas maximum])))
            throw std::runtime_error("节点时间或数值超出当前范围。");
        if ([row.canvas parameter] && [row.canvas parameter]->discrete)
            value = std::round(value);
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
        if ([row.canvas parameter] && curve->points.empty()) {
            const auto &fx=branchGraph.tracks[row.index].effects[row.effect];
            auto it=branchEditors.find(fx.editorLink);
            if (it!=branchEditors.end()) it->second.link->setFromHost(row.parameter,value);
        }
        branchCursor = f;
        NSInteger next = -1;
        for (size_t i = 0; i < curve->points.size(); ++i)
            if (curve->points[i].frame == f)
                next = i;
        if ([row.canvas parameter])
            [self branchEffectsChanged];
        else
            [self branchChanged];
        [self branchSelectTrack:self.branchSelectedTrack point:next];
    } catch (const std::exception &e) {
        self.branchInputInvalid = YES;
        self.parallelStatus.stringValue = ns(e.what());
    }
}
- (void)branchChanged {
    self.branchInputInvalid = NO;
    if (branchAudio) branchAudio->configure(branchGraph);
    self.parallelStatus.stringValue =
        self.playing ? @"正在试听 · 混音调整实时生效，尚未应用" : @"参数已修改 · 可试听后应用";
    for (SKBranchTrack *row in self.branchTracks)
        [row refresh];
}
- (void)branchEffectsChanged {
    for (int bus=0;bus<4;++bus) {
        const auto &chain=branchGraph.inserts(bus);
        for (size_t slot=0;slot<chain.size();++slot) {
            auto it=branchEditors.find(chain[slot].editorLink);
            if (it!=branchEditors.end()) it->second.link->commands().slot.store(int(slot));
        }
    }
    for (auto it=branchEditors.begin(); it!=branchEditors.end();) {
        if ([self branchEffectForEditor:it->first]) { ++it; continue; }
        it->second.link->discard();
        it=branchEditors.erase(it);
        self.afterEditorSnapshot=nil;
    }
    Frame cursor = branchLivePlayback ? std::max(branchCursor, scheduled - parallelRange.begin) : branchCursor;
    cursor = std::clamp<Frame>(cursor, 0, parallelRange.size() - 1);
    branchTracksAudio = preparePreview(parallelSource, parallelRange, cursor, branchGraph, branchTracksAudio, branchBases);
    if (branchAudio) { branchAudio->replace(branchTracksAudio); branchAudio->setMaster(branchGraph.master); }
    [self refreshMasterRack];
    [self branchChanged];
}
- (void)setParallelControlsEnabled:(BOOL)enabled {
    self.branchBusy = !enabled;
    self.branchMasterEdit.enabled = enabled && !branchGraph.master.empty();
    self.branchMasterAdd.enabled = self.branchMasterMenu.enabled = enabled;
    for (SKBranchTrack *row in self.branchTracks)
        [row refresh];
    self.parallelApply.enabled = enabled;
    self.parallelAuditions[0].enabled = enabled;
    self.branchPointTime.enabled = self.branchPointValue.enabled = enabled;
    SKBranchWorkspace *workspace = (SKBranchWorkspace *)self.branchWorkspace;
    workspace.savePreset.enabled = workspace.loadPreset.enabled = enabled;
    [self.root refresh];
}
- (void)refreshParallelMeters {
    [self syncBranchEditors];
    if (!self.branchWorkspace)
        return;
    if (branchAudio) {
        auto message = branchAudio->takeWarning();
        if (!message.empty()) self.parallelStatus.stringValue = ns(message);
    }
    for (SKBranchTrack *row in self.branchTracks) {
        row.meter.level = self.playing ? branchMeter[row.index] : 0;
        row.meter.needsDisplay = YES;
    }
    if (parallelProgress) {
        double p=parallelProgress->load();
        self.branchIndicator.doubleValue=p;
        if (self.branchApplying) {
            self.branchResultProgress.doubleValue=p;
            self.branchResultLabel.stringValue=p>=.94 ? @"正在生成结果波形…" :
                [NSString stringWithFormat:@"正在生成分路混音 · %.0f%%",p*100];
        }
    }
    if (self.previewing && self.playing) {
        branchCursor =
            std::clamp<Frame>(self.playhead - parallelRange.begin, 0, parallelRange.size() - 1);
        for (SKBranchTrack *r in self.branchTracks) {
            r.canvas.needsDisplay = YES;
            if (!r.gain.currentEditor) {
                double gain = branchGraph.tracks[r.index].faderDB;
                r.gain.stringValue = branchValue(gain, true);
                r.fader.doubleValue = faderPosition(gain);
            }
        }
    }
}
- (void)refreshMasterRack {
    self.branchMasterIndex = std::clamp<NSInteger>(self.branchMasterIndex,0,std::max<NSInteger>(0,NSInteger(branchGraph.master.size())-1));
    self.branchMasterEdit.enabled = !self.branchBusy && !branchGraph.master.empty();
    NSMenu *menu = [NSMenu new];
    [menu addItemWithTitle:branchGraph.master.empty() ? @"效果插入" :
        [NSString stringWithFormat:@"效果 · %zu", branchGraph.master.size()] action:nil keyEquivalent:@""];
    for (size_t i = 0; i < branchGraph.master.size(); ++i) {
        const auto &fx = branchGraph.master[i];
        NSMenuItem *slot = [menu addItemWithTitle:[NSString stringWithFormat:@"%zu  %@%@", i+1,
            ns(fx.name), fx.bypass ? @"（旁通）" : @""] action:nil keyEquivalent:@""];
        slot.submenu = [NSMenu new];
        for (NSString *title in @[@"编辑…", @"旁通", @"上移", @"下移", @"移除"]) {
            if (([title isEqual:@"上移"] && !i) || ([title isEqual:@"下移"] && i+1 == branchGraph.master.size())) continue;
            NSMenuItem *item = [slot.submenu addItemWithTitle:title action:@selector(masterInsertAction:) keyEquivalent:@""];
            item.target = self; item.tag = i;
            if ([title isEqual:@"编辑…"]) item.image=branchEditorGlyph();
            if ([title isEqual:@"旁通"]) item.state = fx.bypass ? NSControlStateValueOn : NSControlStateValueOff;
        }
    }
    NSMenuItem *insert = [menu addItemWithTitle:@"插入效果器…" action:@selector(branchInsert:) keyEquivalent:@""];
    insert.target = self; insert.tag = 3;
    self.branchMasterMenu.menu = menu;
}
- (void)masterInsertAction:(NSMenuItem *)sender {
    NSInteger i = sender.tag;
    auto &chain = branchGraph.master;
    if (self.branchBusy || i < 0 || i >= NSInteger(chain.size())) return;
    self.branchMasterIndex = i;
    if ([sender.title isEqual:@"编辑…"]) { [self branchEdit:self.branchMasterAdd]; return; }
    if ([sender.title isEqual:@"移除"]) { [self branchRemove:self.branchMasterAdd]; return; }
    if ([sender.title isEqual:@"旁通"]) chain[i].bypass = !chain[i].bypass;
    else if ([sender.title isEqual:@"上移"] && i > 0) { std::swap(chain[i], chain[i-1]); self.branchMasterIndex=i-1; }
    else if ([sender.title isEqual:@"下移"] && i+1 < NSInteger(chain.size())) { std::swap(chain[i], chain[i+1]); self.branchMasterIndex=i+1; }
    [self branchEffectsChanged];
}
- (void)showBranchPopover:(NSView *)view anchor:(NSView *)anchor focus:(NSView *)focus {
    [self.branchPopover close];
    NSViewController *controller = [NSViewController new];
    controller.view = view;
    NSPopover *pop = [NSPopover new];
    pop.behavior = NSPopoverBehaviorTransient;
    pop.animates = NO;
    pop.contentViewController = controller;
    pop.contentSize = view.frame.size;
    self.branchPopover = pop;
    [pop showRelativeToRect:anchor.bounds ofView:anchor preferredEdge:NSRectEdgeMaxY];
    if (focus)
        [view.window makeFirstResponder:focus];
}
- (void)showPluginChoices:(NSArray *)rows track:(NSInteger)track {
    NSButton *anchor = track == 3 ? self.branchMasterAdd : ((SKBranchTrack *)self.branchTracks[track]).add;
    NSButton *insert = [NSButton buttonWithTitle:@"插入" target:self action:@selector(commitPluginChoice:)];
    insert.tag = track;
    SKPluginBrowser *picker = [[SKPluginBrowser alloc] initWithOwner:self insertButton:insert];
    [picker addSubview:insert];
    insert.frame = NSMakeRect(525, 12, 92, 30);
    insert.keyEquivalent = @"\r";
    self.pluginInsertBrowser = picker;
    picker.rows = rows;
    [picker filterPlugins:nil];
    [self showBranchPopover:picker anchor:anchor focus:picker.search];
}
- (void)branchInsert:(id)sender {
    NSInteger track = [sender tag];
    if (!self.branchWorkspace || self.branchBusy || track < 0 || track > 3)
        return;
    if (!self.installedPlugins && !self.scanningPlugins)
        [self refreshPlugins:nil];
    [self showPluginChoices:self.installedPlugins track:track];
}
- (void)commitPluginChoice:(NSButton *)sender {
    NSDictionary *p = [self.pluginInsertBrowser selectedPlugin];
    NSInteger track = sender.tag;
    if (!p || self.branchBusy || !self.branchWorkspace || !self.branchPopover.shown)
        return;
    [self.branchPopover close];
    self.pluginInsertBrowser = nil;
    if (p[@"effect"]) {
        [self probeBranchEffect:effectFromJSON(p[@"effect"]) track:track];
        return;
    }
    HostedEffect effect;
    effect.name = str(p[@"name"]);
    effect.format = str(p[@"format"]);
    effect.path = str(p[@"path"]);
    if (effect.format == "AU")
        effect.identifier = str(p[@"identifier"]);
    [self probeBranchEffect:effect track:track];
}
- (void)probeBranchEffect:(HostedEffect)effect track:(NSInteger)track {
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
                        NSMutableArray *choices=[NSMutableArray new];
                        for (const auto &option : *effects)
                            [choices addObject:@{@"name":ns(option.name),@"format":@"VST3",
                                @"identifier":ns(option.identifier),@"effect":effectJSON(option)}];
                        [self showPluginChoices:choices track:track];
                        return;
                    }
                    [self probeBranchEffect:(*effects)[choice] track:track];
                    return;
                }
                auto &chain = self->branchGraph.inserts((int)track);
                chain.push_back(effects->front());
                if (track < 3) {
                    SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[track];
                    row.effect = chain.size() - 1; row.parameter = -1;
                    [self branchSelectTrack:track point:-1];
                }
                if (track==3) self.branchMasterIndex=chain.size()-1;
                [self branchEffectsChanged];
                [self branchEdit:track==3 ? self.branchMasterEdit : ((SKBranchTrack *)self.branchTracks[track]).edit];
                self.parallelStatus.stringValue = track == 3 ? @"Master 效果器已插入" : @"效果器已插入";

            });
        }
    });
}
- (void)branchRemove:(id)sender {
    NSInteger track = [sender tag];
    if (self.branchBusy || track < 0 || track > 3)
        return;
    SKBranchTrack *row = track < 3 ? (SKBranchTrack *)self.branchTracks[track] : nil;
    auto &effects = branchGraph.inserts((int)track);
    NSInteger index = row ? row.effect : self.branchMasterIndex;
    if (index < 0 || index >= NSInteger(effects.size())) return;
    effects.erase(effects.begin() + index);
    row.parameter = -1;
    [self branchEffectsChanged];
    if (row) [self branchSelectTrack:track point:-1];
}
- (void)seekBranch:(Frame)cursor {
    BOOL running = self.playing, paused = self.paused;
    if (running || paused) [self stop];
    branchCursor = std::clamp<Frame>(cursor, 0, parallelRange.size()-1);
    self.playhead = parallelRange.begin + branchCursor;
    if (running || paused) {
        branchStartPaused = paused;
        [self startBranchPreviewAtCursor];
        branchStartPaused = false;
    }
}
- (void)parallelAudition:(id)sender {
    if ((self.playing || self.paused) && self.previewing) {
        [self stopParallel:nil];
        return;
    }
    if (!self.branchWorkspace || self.branchBusy) return;
    [self.window makeFirstResponder:nil];
    if (self.branchInputInvalid) return;
    [self startBranchPreviewAtCursor];
}
- (void)startBranchPreviewAtCursor {
    // A seek must not replay a wet block cached before the latest knob movement.
    for (size_t t=0; t<3; ++t)
        for (const auto &fx : branchGraph.tracks[t].effects)
            if (!fx.editorLink.empty()) { branchTracksAudio[t].reset(); break; }
    branchTracksAudio = preparePreview(parallelSource, parallelRange, branchCursor, branchGraph, branchTracksAudio, branchBases);
    [self playFrom:parallelRange.begin + branchCursor range:parallelRange document:parallelSource preview:YES pendingKeys:NO];
    self.parallelStatus.stringValue = @"正在试听三轨混合 · 未修改原音频";
}
- (void)branchTransport:(NSInteger)tag {
    if (!self.branchWorkspace) return;
    if (self.branchApplying && tag != 31) return;
    if (tag == 31 || (tag == 30 && (self.branchBusy || self.playing || self.paused))) {
        [self stopParallel:nil];
    } else if (!self.branchBusy) {
        if (tag == 30)
            [self parallelAudition:nil];
        else if (tag == 35) {
            if (self.playing) {
                if (playbackFeed) playbackFeed->setPaused(true);
                [self.player pause];
                self.playing = NO;
                self.paused = YES;
            } else if (self.paused) {
                if (playbackFeed) playbackFeed->setPaused(false);
                else [self.player play];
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
    [self applyBranchMix];
}
- (void)bakeBranchTrack:(id)sender {
    NSInteger index = [sender tag];
    if (!self.branchWorkspace || self.branchBusy || index < 0 || index > 2) return;
    [self.window makeFirstResponder:nil];
    if (self.branchInputInvalid || branchGraph.tracks[index].effects.empty()) return;
    if ([self captureEditorsForBus:index then:^{ [self bakeBranchTrack:sender]; }]) return;
    [self stop];
    [self setParallelControlsEnabled:NO];
    self.parallelStatus.stringValue = @"正在将效果组写入本轨…";
    auto cancel = parallelCancellation = std::make_shared<std::atomic<bool>>(false);
    auto progress = parallelProgress = std::make_shared<std::atomic<double>>(0);
    uint64_t token = ++parallelGeneration;
    auto base = branchBases[index] ? *branchBases[index] : parallelSource;
    Range range = parallelRange;
    BranchGraph solo;
    solo.tracks[0].effects = branchGraph.tracks[index].effects;
    NSDictionary *request = @{@"operation":@"render", @"rate":@(base.rate), @"channels":@(base.channels),
        @"frames":@(range.size()), @"graph":graphJSON(solo)};
    auto result = std::make_shared<Document>();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                auto rendered = pluginJob(request, base.samples(range), [progress](double p){progress->store(p);},
                    [cancel]{return cancel->load();});
                auto clip = Document::from(base.rate, base.channels, std::move(rendered.audio));
                *result = base.replace(range, clip.pieces);
            } catch (const std::exception &e) { error = ns(e.what()); }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!self.branchWorkspace || token != self->parallelGeneration) return;
                self->parallelCancellation.reset(); self->parallelProgress.reset();
                [self setParallelControlsEnabled:YES];
                if (error) { self.parallelStatus.stringValue = error; return; }
                self->branchBases[index] = std::move(*result);
                self->branchGraph.tracks[index].effects.clear();
                self->branchTracksAudio[index].reset();
                SKBranchTrack *row = (SKBranchTrack *)self.branchTracks[index];
                row.effect = row.parameter = -1;
                [row rebuildParameters];
                [self branchEffectsChanged];
                [self branchSelectTrack:index point:-1];
                self.branchIndicator.doubleValue = 1;
                self.parallelStatus.stringValue = @"效果组已写入本轨，可继续插入效果器";
            });
        }
    });
}
- (void)showBranchResultProgress:(BOOL)show {
    self.branchApplying = show;
    for (auto &[path, session] : branchEditors)
        session.link->commands().hiddenForRender.store(show);
    self.branchWorkspace.hidden = show;
    self.branchMasterRack.hidden = show;
    if (show && !self.branchResultBanner) {
        NSVisualEffectView *banner = [NSVisualEffectView new];
        banner.material = NSVisualEffectMaterialPopover;
        banner.state = NSVisualEffectStateActive;
        self.branchResultLabel = field(@"正在读取插件设置…", 14);
        self.branchResultLabel.frame = NSMakeRect(12, 24, 460, 21);
        self.branchResultProgress = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(12, 9, 320, 9)];
        self.branchResultProgress.indeterminate = NO;
        self.branchResultProgress.minValue = 0;
        self.branchResultProgress.maxValue = 1;
        NSButton *cancel = [NSButton buttonWithTitle:@"取消并回到分路"
                                              target:self
                                              action:@selector(stopParallel:)];
        cancel.frame = NSMakeRect(490, 10, 145, 30);
        [banner addSubview:self.branchResultLabel];
        [banner addSubview:self.branchResultProgress];
        [banner addSubview:cancel];
        self.branchResultBanner = banner;
        [self.root addSubview:banner positioned:NSWindowBelow relativeTo:self.root.busyOverlay];
    }
    if (!show) {
        [self.branchResultBanner removeFromSuperview];
        self.branchResultBanner = nil;
        self.branchResultLabel = nil;
        self.branchResultProgress = nil;
    }
    self.root.needsLayout = YES;
    [self.root layoutSubtreeIfNeeded];
    [self.root refresh];
}
- (void)applyBranchMix {
    if (!self.branchWorkspace || self.branchBusy)
        return;
    [self.window makeFirstResponder:nil];
    if (self.branchInputInvalid)
        return;
    if (self.branchApplying && !usingEditorSnapshot)
        return;
    if (!self.branchApplying) {
        if (self.afterEditorSnapshot)
            return;
        [self.branchPopover close];
        [self showBranchResultProgress:YES];
    }
    if ([self captureEditorsForBus:-1
                              then:^{
                                  [self applyBranchMix];
                              }])
        return;
    [self stop];
    // The exact plugin states are captured. Retire audition workers before the offline render.
    branchTracksAudio = {};
    [self setParallelControlsEnabled:NO];
    self.parallelStatus.stringValue = @"正在处理三轨…";
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto progress = std::make_shared<std::atomic<double>>(0);
    parallelCancellation = cancel;
    parallelProgress = progress;
    uint64_t token = ++parallelGeneration;
    Document originalAudio = parallelSource;
    BranchSources bases = branchBases;
    Range range = parallelRange;
    auto output = std::make_shared<Document>();
    self.branchResultLabel.stringValue = @"正在准备混音音频…";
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
                BranchStems stems;
                for (int t = 0; t < 3; ++t) {
                    if (cancel->load())
                        throw std::runtime_error("分路处理已取消。");
                    if (bases[t])
                        stems[t] = bases[t]->samples(range);
                }
                auto job = pluginJob(
                    request, input, [progress](double p) { progress->store(.03 + .90 * p); },
                    [cancel] { return cancel->load(); }, {}, &stems);
                progress->store(.94);
                if (job.audio == input) {
                    *output = originalAudio;
                } else {
                    Frame fade = std::min<Frame>(llround(originalAudio.rate * .015), range.size() / 2);
                    auto blendEdge = [&](Frame f, Frame distance) {
                        double wet = fade > 1 ? .5 - .5 * std::cos(M_PI * distance / (fade - 1)) : 0.;
                        for (int c = 0; c < originalAudio.channels; ++c) {
                            size_t i = size_t(f) * originalAudio.channels + c;
                            job.audio[i] = float(input[i] * (1 - wet) + job.audio[i] * wet);
                        }
                    };
                    if (range.begin > 0)
                        for (Frame f = 0; f < fade; ++f)
                            blendEdge(f, f);
                    if (range.end < originalAudio.frames())
                        for (Frame f = 0; f < fade; ++f)
                            blendEdge(range.size() - 1 - f, f);
                    if (cancel->load())
                        throw std::runtime_error("分路处理已取消。");
                    progress->store(.97);
                    auto clip =
                        Document::from(originalAudio.rate, originalAudio.channels, std::move(job.audio));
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
                    [self showBranchResultProgress:NO];
                    self.parallelStatus.stringValue = error;
                    return;
                }
                self.branchIndicator.doubleValue = 1;
                if (output->revision != self->parallelSource.revision)
                    self->editor.commit(*output, range, "三轨分路处理");
                NSInteger saveTag = self.branchSaveTag;
                BOOL changed = output->revision != self->parallelSource.revision;
                [self cancelParallel:nil];
                self.playhead = range.begin;
                self->editor.fit();
                self.status =
                    changed ? @"分路混音已应用 · ⌘Z 可一次撤销" : @"已返回波形 · 混音结果与原音频一致";
                [self refresh];
                if (saveTag)
                    [self command:@(saveTag)];
            });
        }
    });
}
- (void)stopParallel:(id)sender {
    if (self.branchApplying) [self showBranchResultProgress:NO];
    self.afterEditorSnapshot = nil;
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
    [self.branchPopover close];
    self.branchPopover=nil; self.pluginInsertBrowser=nil; self.activePresetURL=nil;
    [self.window makeFirstResponder:nil];
    [self.branchWorkspace removeFromSuperview];
    self.branchWorkspace = nil;
    for (auto &entry : branchEditors) entry.second.link->discard();
    branchEditors.clear();
    [self.branchMasterRack removeFromSuperview];
    self.branchMasterEdit = nil; self.branchMasterRack = nil; self.branchMasterMenu = nil; self.branchMasterAdd = nil;
    branchBases = {};
    self.branchTracks = nil;
    self.branchSaveTag = 0;
    parallelSource = Document();
    branchTracksAudio = {};
    self.panelOpen = NO;
    [self refresh];
    [self.root layoutSubtreeIfNeeded];
    [self.window makeFirstResponder:self.root.wave];
}
#ifdef SK_UI_CHECKS
- (std::vector<float>)branchPlaybackSamples:(Range)range {
    // Independent transport at the requested position for offline/preview comparisons.
    auto tracks = preparePreview(parallelSource, parallelRange, range.begin - parallelRange.begin, branchGraph, {}, branchBases);
    BranchPlayback test(parallelSource, parallelRange, tracks, branchGraph, std::make_shared<std::atomic<bool>>(false), branchBases);
    std::array<float, 3> peaks{};
    std::vector<float> result;
    for (Frame f = range.begin; f < range.end; f += 512) {
        auto v = test.read({f, std::min(f + 512, range.end)}, peaks);
        result.insert(result.end(), v.begin(), v.end());
    }
    return result;
}
#endif
- (HostedEffect *)branchEffectForEditor:(const std::string &)path {
    for (int bus = 0; bus < 4; ++bus)
        for (auto &fx : branchGraph.inserts(bus))
            if (fx.editorLink == path)
                return &fx;
    return nullptr;
}
- (void)readEditorState:(NSString *)file effect:(HostedEffect &)fx {
    NSString *path = [ns(fx.editorLink) stringByAppendingPathComponent:file];
    NSData *data = [NSData dataWithContentsOfFile:path];
    NSDictionary *json = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    if (![json isKindOfClass:NSDictionary.class] || ![json[@"state"] isKindOfClass:NSString.class] ||
        ![json[@"controllerState"] isKindOfClass:NSString.class])
        throw std::runtime_error("未能读取效果器的完整状态。");
    fx.state = str(json[@"state"]);
    fx.controllerState = str(json[@"controllerState"]);
}
- (BOOL)captureEditorsForBus:(NSInteger)bus then:(void (^)(void))action {
    if (usingEditorSnapshot || branchEditors.empty())
        return NO;
    if (self.afterEditorSnapshot)
        return YES;
    bool waiting = false;
    for (auto &entry : branchEditors)
        entry.second.requested = 0;
    for (int i = 0; i < 4; ++i)
        if (bus < 0 || bus == i)
            for (const auto &fx : branchGraph.inserts(i)) {
                auto it = branchEditors.find(fx.editorLink);
                if (it == branchEditors.end())
                    continue;
                auto &session = it->second;
                session.requested = ++session.link->commands().snapshot;
                waiting = true;
            }
    if (waiting) {
        self.afterEditorSnapshot = action;
        editorSnapshotDeadline = NSProcessInfo.processInfo.systemUptime + 10;
    }
    return waiting;
}
- (void)syncBranchEditors {
    if (!self.branchWorkspace)
        return;
    bool waiting = false, settingsChanged = false, needsRefresh = false;
    NSUInteger toggle = 0, pause = 0;
    try {
        for (auto &[path, session] : branchEditors) {
            auto *fx = [self branchEffectForEditor:path];
            if (!fx)
                continue;
            auto &cmd = session.link->commands();
            cmd.audition.store(self.playing && branchLivePlayback && !fx->bypass);
            settingsChanged |= session.link->update(fx->parameters, session.revision);
            auto spaces = cmd.space.load(), pauses = cmd.pause.load();
            toggle += spaces - session.space;
            pause += pauses - session.pause;
            session.space = spaces;
            session.pause = pauses;
            auto opaque = cmd.opaque.load();
            if (opaque != session.opaque) {
                [self readEditorState:@"private.json" effect:*fx];
                session.opaque = opaque;
                needsRefresh = true;
            }
            if (self.afterEditorSnapshot && session.requested) {
                if (cmd.completed.load() == session.requested) {
                    [self readEditorState:@"snapshot.json" effect:*fx];
                    session.link->update(fx->parameters, session.revision);
                    session.requested = 0;
                } else
                    waiting = true;
            }
        }
        if (waiting && NSProcessInfo.processInfo.systemUptime > editorSnapshotDeadline)
            throw std::runtime_error("插件尚未返回当前设置，请重试。");
    } catch (const std::exception &e) {
        self.afterEditorSnapshot = nil;
        if (self.branchApplying) [self showBranchResultProgress:NO];
        self.parallelStatus.stringValue = ns(e.what());
        return;
    }
    if (needsRefresh && !self.branchApplying)
        [self branchEffectsChanged];
    else if (settingsChanged)
        [self branchSelectTrack:self.branchSelectedTrack point:self.branchSelectedPoint];
    if ((toggle & 1) && !self.branchBusy && !self.branchApplying)
        [self branchTransport:30];
    if ((pause & 1) && !self.branchBusy && !self.branchApplying)
        [self branchTransport:35];
    if (!waiting && self.afterEditorSnapshot) {
        void (^action)(void) = self.afterEditorSnapshot;
        self.afterEditorSnapshot = nil;
        usingEditorSnapshot = true;
        @try {
            action();
        } @finally {
            usingEditorSnapshot = false;
        }
    }
}
- (void)branchEdit:(id)sender {
    NSInteger track = [sender tag];
    if (!self.branchWorkspace || self.branchBusy || track < 0 || track > 3)
        return;
    SKBranchTrack *row = track < 3 ? (SKBranchTrack *)self.branchTracks[track] : nil;
    NSInteger index = row ? row.effect : self.branchMasterIndex;
    auto &chain = branchGraph.inserts((int)track);
    if (index < 0 || index >= NSInteger(chain.size()))
        return;
    [self.window makeFirstResponder:nil];
    if (self.branchInputInvalid)
        return;
    auto &fx = chain[index];
    auto current = branchEditors.find(fx.editorLink);
    if (current != branchEditors.end()) {
        ++current->second.link->commands().raise;
        return;
    }
    std::shared_ptr<PluginEditorLink> link;
    try {
        link = std::make_shared<PluginEditorLink>(fx.parameters);
    } catch (const std::exception &e) {
        self.parallelStatus.stringValue = ns(e.what());
        return;
    }
    NSRect screen=(self.window.screen ?: NSScreen.mainScreen).visibleFrame;
    NSMutableArray *others=[NSMutableArray new];
    for (auto &[path,session]:branchEditors) {
        auto &cmd=session.link->commands();
        NSRect frame=NSMakeRect(cmd.x.load(),cmd.y.load(),cmd.width.load(),cmd.height.load());
        if (NSIsEmptyRect(frame)) {
            // Reserve a visible corner while a slower vendor creates its first window.
            NSSize estimate=NSMakeSize(NSWidth(screen)*.5,NSHeight(screen)*.55);
            frame=NSMakeRect(others.count%2 ? NSMaxX(screen)-estimate.width : NSMinX(screen),
                others.count%4<2 ? NSMaxY(screen)-estimate.height : NSMinY(screen),estimate.width,estimate.height);
        }
        [others addObject:NSStringFromRect(frame)];
    }
    link->commands().slot.store(int(index));
    fx.editorLink = link->path;
    branchEditors.emplace(link->path, BranchEditor{link});
    NSDictionary *request = @{
        @"operation" : @"edit",
        @"effect" : effectJSON(fx),
        @"rate" : @(parallelSource.rate),
        @"channels" : @(parallelSource.channels),
        @"editorDirectory" : ns(link->path),
        @"placement" : @{@"bus":(@[@"A 轨",@"B 轨",@"C 轨",@"Master"])[track],
                         @"screen":NSStringFromRect(screen),
                         @"others":others}
    };
    [self branchEffectsChanged];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSDictionary *state = nil;
            NSString *error = nil;
            try {
                state =
                    pluginJob(request, {}, {}, [link] { return link->cancelled.load(); }).metadata[@"effect"];
            } catch (const std::exception &e) {
                error = ns(e.what());
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                auto it = self->branchEditors.find(link->path);
                if (it == self->branchEditors.end())
                    return;
                auto *fx = [self branchEffectForEditor:link->path];
                if (fx) {
                    link->update(fx->parameters, it->second.revision);
                    if (state) {
                        fx->state = str(state[@"state"]);
                        fx->controllerState = str(state[@"controllerState"]);
                    }
                    fx->editorLink.clear();
                }
                self->branchEditors.erase(it);
                if (error) {
                    self.afterEditorSnapshot = nil;
                    if (self.branchApplying) [self showBranchResultProgress:NO];
                }
                [self branchEffectsChanged];
                if (error)
                    self.parallelStatus.stringValue = error;
            });
        }
    });
}
- (NSURL *)branchPresetDirectory {
    NSString *base =
        self.renderPath
            ? self.renderPath.stringByDeletingLastPathComponent
            : [NSHomeDirectory()
                  stringByAppendingPathComponent:@"Library/Application Support/WaveStudio"];
    NSURL *url =
        [NSURL fileURLWithPath:[base stringByAppendingPathComponent:@"分路预制"] isDirectory:YES];
    [[NSFileManager defaultManager] createDirectoryAtURL:url
                             withIntermediateDirectories:YES
                                              attributes:nil
                                                   error:nil];
    return url;
}
- (void)refreshPresetList {
    SKBranchWorkspace *work = (SKBranchWorkspace *)self.branchWorkspace;
    NSMenu *menu = [NSMenu new];
    [menu addItemWithTitle:self.activePresetURL.lastPathComponent.stringByDeletingPathExtension ?: @"分路预制"
                    action:nil
             keyEquivalent:@""];
    NSArray *files =
        [[NSFileManager defaultManager] contentsOfDirectoryAtURL:[self branchPresetDirectory]
                                      includingPropertiesForKeys:@[ NSURLIsRegularFileKey ]
                                                         options:NSDirectoryEnumerationSkipsHiddenFiles
                                                           error:nil];
    files = [files sortedArrayUsingComparator:^NSComparisonResult(NSURL *a, NSURL *b) {
        return [a.lastPathComponent localizedStandardCompare:b.lastPathComponent];
    }];
    for (NSURL *url in files) {
        NSNumber *regular = nil;
        if (![url.pathExtension.lowercaseString isEqual:@"skbranch"] ||
            ![url getResourceValue:&regular forKey:NSURLIsRegularFileKey error:nil] || !regular.boolValue)
            continue;
        NSMenuItem *item = [menu addItemWithTitle:url.lastPathComponent.stringByDeletingPathExtension
                                           action:@selector(branchLoadPreset:)
                                    keyEquivalent:@""];
        item.representedObject = url;
        item.target = self;
        if ([url isEqual:self.activePresetURL])
            item.state = NSControlStateValueOn;
    }
    if (menu.numberOfItems == 1) {
        [menu addItemWithTitle:@"暂无已保存的预制" action:nil keyEquivalent:@""].enabled = NO;
    }
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"从其他位置载入…" action:@selector(branchLoadPreset:) keyEquivalent:@""].target =
        self;
    work.loadPreset.menu = menu;
}
- (void)branchSavePreset:(id)sender {
    if (!self.branchWorkspace || self.branchBusy)
        return;
    [self.window makeFirstResponder:nil];
    if (self.branchInputInvalid)
        return;
    NSView *form = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 320, 84)];
    self.presetName = [[NSTextField alloc] initWithFrame:NSMakeRect(14, 46, 292, 25)];
    self.presetName.placeholderString = @"预制名称";
    self.presetName.stringValue = self.activePresetURL.lastPathComponent.stringByDeletingPathExtension ?: @"";
    self.pendingOverwriteURL = nil;
    NSButton *save = [NSButton buttonWithTitle:@"保存" target:self action:@selector(commitPresetName:)];
    save.frame = NSMakeRect(200, 8, 105, 29);
    save.keyEquivalent = @"\r";
    self.presetName.target = save;
    self.presetName.action = @selector(performClick:);
    [form addSubview:self.presetName];
    [form addSubview:save];
    [self showBranchPopover:form
                     anchor:((SKBranchWorkspace *)self.branchWorkspace).savePreset
                      focus:self.presetName];
    [self.presetName selectText:nil];
}
- (void)commitPresetName:(NSButton *)sender {
    NSString *name = [self.presetName.stringValue
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!name.length || [name hasPrefix:@"."] ||
        [name lengthOfBytesUsingEncoding:NSUTF8StringEncoding] > 240 ||
        [name rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"/:"]].location !=
            NSNotFound) {
        self.presetName.placeholderString = @"请输入有效的预制名称";
        self.parallelStatus.stringValue = @"预制名称不能为空，不能以点开头或包含 /、:。";
        [self.presetName selectText:nil];
        return;
    }
    NSURL *url = [[[self branchPresetDirectory] URLByAppendingPathComponent:name]
        URLByAppendingPathExtension:@"skbranch"];
    if ([[NSFileManager defaultManager] fileExistsAtPath:url.path] &&
        ![self.pendingOverwriteURL isEqual:url]) {
        self.pendingOverwriteURL = url;
        sender.title = @"替换同名预制";
        return;
    }
    [self.branchPopover close];
    [self writeBranchPreset:url];
}
- (void)writeBranchPreset:(NSURL *)url {
    if ([self captureEditorsForBus:-1
                              then:^{
                                  [self writeBranchPreset:url];
                              }])
        return;
    NSError *error = nil;
    NSData *data = [NSJSONSerialization
        dataWithJSONObject:branchPresetJSON(branchGraph, parallelRange.size(), parallelSource.rate)
                   options:NSJSONWritingPrettyPrinted
                     error:&error];
    if (!data || ![data writeToURL:url options:NSDataWritingAtomic error:&error])
        self.parallelStatus.stringValue = error.localizedDescription ?: @"分路预制保存失败";
    else {
        self.activePresetURL = url;
        [self refreshPresetList];
        self.parallelStatus.stringValue = [@"分路预制已保存 · "
            stringByAppendingString:url.lastPathComponent.stringByDeletingPathExtension];
    }
}
- (void)branchLoadPreset:(NSMenuItem *)sender {
    if (!self.branchWorkspace || self.branchBusy)
        return;
    if (sender.representedObject) {
        [self loadBranchPresetURL:sender.representedObject];
        return;
    }
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.allowedContentTypes = @[ [UTType typeWithFilenameExtension:@"skbranch"] ?: UTTypeData ];
    [panel beginSheetModalForWindow:self.window
                  completionHandler:^(NSModalResponse result) {
                      if (result == NSModalResponseOK && self.branchWorkspace && !self.branchBusy)
                          [self loadBranchPresetURL:panel.URL];
                  }];
}
- (void)loadBranchPresetURL:(NSURL *)url {
    try {
        NSNumber *bytes = nil;
        [url getResourceValue:&bytes forKey:NSURLFileSizeKey error:nil];
        if (bytes.unsignedLongLongValue > 128 * 1024 * 1024)
            throw std::runtime_error("分路预制文件过大。");
        NSData *data = [NSData dataWithContentsOfURL:url];
        auto next = branchPresetFromJSON(
            data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil,
            parallelRange.size());
        // Keep all current settings if any required plugin can no longer be loaded.
        [self validateBranchPreset:next url:url];
    } catch (const std::exception &e) {
        self.parallelStatus.stringValue = ns(e.what());
    }
}
- (void)validateBranchPreset:(BranchGraph)next {
    [self validateBranchPreset:next url:nil];
}
- (void)validateBranchPreset:(BranchGraph)next url:(NSURL *)url {
    [self setParallelControlsEnabled:NO];
    self.parallelStatus.stringValue = @"正在读取分路预制及效果器…";
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    parallelCancellation = cancel;
    uint64_t token = ++parallelGeneration;
    double rate = parallelSource.rate;
    int channels = parallelSource.channels;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *error = nil;
            try {
                for (int bus = 0; bus < 4; ++bus)
                    for (const auto &e : next.inserts(bus))
                        pluginJob(
                            @{
                                @"operation" : @"inspect",
                                @"effect" : effectJSON(e),
                                @"rate" : @(rate),
                                @"channels" : @(channels)
                            },
                            {}, {}, [cancel] { return cancel->load(); });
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
                self->branchGraph = applyBranchPreset(next, self->branchGraph);
                self.activePresetURL=url;
                [self refreshPresetList];
                for (SKBranchTrack *row in self.branchTracks) {
                    row.effect = row.parameter = -1;
                    [row refresh];
                    [row rebuildParameters];
                }
                [self branchEffectsChanged];
                [self branchSelectTrack:0 point:-1];
                if (!self.branchBusy)
                    self.parallelStatus.stringValue = @"分路预制已载入 · 尚未应用";
            });
        }
    });
}
@end
