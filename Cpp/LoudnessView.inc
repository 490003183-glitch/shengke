@implementation SKLoudnessView
- (instancetype)initWithFrame:(NSRect)frame {
    if (self = [super initWithFrame:frame]) {
        self.reset = [NSButton buttonWithTitle:@"重置" target:self action:@selector(resetReading:)];
        self.reset.bezelStyle = NSBezelStyleRounded;
        self.reset.font = [NSFont systemFontOfSize:11];
        [self.reset setAccessibilityLabel:@"重置本次播放响度统计"];
        [self addSubview:self.reset];
        self.toolTip = @"LUFS · 补偿和效果之后、监听音量之前。瞬时400 ms、短时3 s；累计值只统计本次已播放内容。暂停保留，重新播放或重置后重新累计。";
        [self setAccessibilityRole:NSAccessibilityGroupRole];
        [self setAccessibilityLabel:@"实时响度表"];
    }
    return self;
}
- (BOOL)isFlipped { return YES; }
- (void)layout {
    [super layout];
    self.reset.frame = NSMakeRect(12, self.bounds.size.height - 36, self.bounds.size.width - 24, 25);
}
- (void)resetReading:(id)sender {
    self.owner->loudnessReading = {};
    self.owner->loudnessDisplayEpoch = self.owner->playbackFeed ? self.owner->playbackFeed->resetLoudness() : 0;
    self.needsDisplay = YES;
}
- (NSString *)value:(double)v ready:(BOOL)ready {
    if (!self.owner->loudnessReading.available) return @"不可用";
    if (!ready) return @"—";
    return std::isfinite(v) && v >= -120 ? [NSString stringWithFormat:@"%.1f", v] : @"−∞";
}
- (void)drawRect:(NSRect)dirty {
    auto r = self.owner->loudnessReading;
    double w = self.bounds.size.width, h = self.bounds.size.height;
    [color(.075, .09, .105) setFill]; fill(self.bounds);
    line(NSMakePoint(.5, 0), NSMakePoint(.5, h), color(1, 1, 1, .10), 1);
    textIn(@"响度", NSMakeRect(8, 15, w - 16, 24), 15, NSColor.labelColor, NO, NO, NSTextAlignmentCenter);
    textIn(@"LUFS", NSMakeRect(8, 40, w - 16, 17), 10, secondary(), YES, NO, NSTextAlignmentCenter);
    double top = 80, height = std::max(60., h - 304);
    for (int i = 0; i <= 5; ++i) {
        double y = top + height * i / 5;
        line(NSMakePoint(14, y), NSMakePoint(55, y), color(1, 1, 1, .10), .5);
        label([NSString stringWithFormat:@"%d", -12 * i], NSMakePoint(64, y - 7), 10, secondary(), YES);
    }
    double values[] = {r.momentary, r.shortTerm};
    NSColor *accents[] = {mint(), color(.48, .68, .96)};
    for (int i = 0; i < 2; ++i) {
        double x = 18 + i * 22;
        [color(.15, .18, .20) setFill]; fill(NSMakeRect(x, top, 12, height));
        double level = std::isfinite(values[i]) ? std::clamp((values[i] + 60) / 60, 0., 1.) : 0;
        [(values[i] > 0 ? NSColor.systemRedColor : accents[i]) setFill];
        fill(NSMakeRect(x, top + height * (1 - level), 12, height * level));
        label(i ? @"S" : @"M", NSMakePoint(x + 2, top - 18), 10, accents[i], YES);
    }
    NSString *numbers[] = {[self value:r.momentary ready:r.seconds >= .4],
                           [self value:r.shortTerm ready:r.seconds >= 3],
                           [self value:r.integrated ready:r.seconds >= .4]};
    NSArray<NSString *> *titles = @[@"瞬时 M", @"短时 S", @"累计 I"];
    for (int i = 0; i < 3; ++i) {
        double y = h - 211 + i * 51;
        textIn(titles[i], NSMakeRect(6, y, w - 12, 16), 10, secondary(), NO, NO, NSTextAlignmentCenter);
        textIn(numbers[i], NSMakeRect(6, y + 16, w - 12, 28), 22,
               i == 2 ? NSColor.labelColor : accents[i], YES, NO, NSTextAlignmentCenter);
    }
    textIn(@"本次播放", NSMakeRect(4, h - 57, w - 8, 16), 9, secondary(), NO, NO, NSTextAlignmentCenter);
    [self setAccessibilityValue:[NSString stringWithFormat:@"瞬时 %@ LUFS，短时 %@ LUFS，累计 %@ LUFS", numbers[0], numbers[1], numbers[2]]];
}
@end
