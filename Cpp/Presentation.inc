// Native presentation preserving the established waveform-editor layout.
static NSColor *secondary() {
    return color(1, 1, 1, .50);
}
static NSImage *symbolImage(NSString *name, CGFloat size, NSColor *tint) {
    if (!name.length)
        return nil;
    tint = tint ?: NSColor.labelColor;
    NSImage *image = [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
    auto config =
        [[NSImageSymbolConfiguration configurationWithPointSize:size weight:NSFontWeightRegular]
            configurationByApplyingConfiguration:[NSImageSymbolConfiguration
                                                     configurationWithPaletteColors:@[ tint ]]];
    return [image imageWithSymbolConfiguration:config];
}
static void symbol(NSString *name, NSRect rect, NSColor *tint) {
    NSImage *image = symbolImage(name, rect.size.height, tint);
    if (!image)
        return;
    NSSize size = image.size;
    double scale = std::min(rect.size.width / size.width, rect.size.height / size.height);
    NSRect dest =
        NSMakeRect(NSMidX(rect) - size.width * scale / 2, NSMidY(rect) - size.height * scale / 2,
                   size.width * scale, size.height * scale);
    [image drawInRect:dest
              fromRect:NSZeroRect
             operation:NSCompositingOperationSourceOver
              fraction:1
        respectFlipped:YES
                 hints:nil];
}
static void textIn(NSString *text, NSRect rect, CGFloat size, NSColor *tint, BOOL mono = NO,
                   BOOL wrap = NO, NSTextAlignment align = NSTextAlignmentLeft) {
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.alignment = align;
    style.lineBreakMode = wrap ? NSLineBreakByWordWrapping : NSLineBreakByTruncatingTail;
    style.lineSpacing = wrap ? 4 : 0;
    auto attributes = textAttributes(size, tint, mono);
    attributes[NSParagraphStyleAttributeName] = style;
    [text drawInRect:rect withAttributes:attributes];
}
static NSString *preciseTime(Frame frame, double rate) {
    int64_t us = std::max<int64_t>(0, llround(frame / rate * 1000000));
    return [NSString stringWithFormat:@"%02lld:%02lld:%02lld.%06lld", us / 3600000000,
                                      us / 60000000 % 60, us / 1000000 % 60, us % 1000000];
}
static NSTextField *field(NSString *text, CGFloat size) {
    NSTextField *f = [NSTextField labelWithString:text];
    f.font = [NSFont systemFontOfSize:size];
    f.lineBreakMode = NSLineBreakByTruncatingTail;
    return f;
}
static SKActionButton *button(SKApp *owner, NSString *title, NSInteger tag) {
    SKActionButton *b = [[SKActionButton alloc] initWithFrame:NSZeroRect];
    b.title = title;
    b.target = owner;
    b.action = @selector(command:);
    b.tag = tag;
    b.font = [NSFont systemFontOfSize:12];
    b.bordered = NO;
    b.symbolSize = 14;
    b.tint = color(1, 1, 1, .85);
    b.toolTip = title;
    [b setAccessibilityLabel:title];
    return b;
}
static void plain(NSButton *button, NSString *name) {
    SKActionButton *b = (SKActionButton *)button;
    b.appearanceKind = 1;
    b.symbol = name;
}
@implementation SKActionButton
- (BOOL)isFlipped {
    return YES;
}
- (BOOL)acceptsFirstResponder {
    return NO;
}
- (void)drawRect:(NSRect)r {
    NSColor *foreground = self.enabled ? (self.tint ?: color(1, 1, 1, .85)) : color(1, 1, 1, .22);
    if (self.appearanceKind == 0 || self.appearanceKind == 3 || self.highlighted) {
        NSColor *back =
            self.appearanceKind == 3 ? mint() : color(1, 1, 1, self.enabled ? .18 : .06);
        if (self.highlighted)
            back = [back blendedColorWithFraction:.15 ofColor:NSColor.whiteColor];
        [back setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 0, 1)
                                         xRadius:self.appearanceKind == 3 ? 9 : 5
                                         yRadius:self.appearanceKind == 3 ? 9 : 5] fill];
        if (self.appearanceKind == 3)
            foreground = color(0, 0, 0, self.enabled ? 1 : .3);
    }
    if (self.appearanceKind == 2) {
        symbol(self.symbol, NSMakeRect((self.bounds.size.width - 20) / 2, 3, 20, 18), foreground);
        textIn(self.title, NSMakeRect(0, 27, self.bounds.size.width, 16), 11, foreground, NO, NO,
               NSTextAlignmentCenter);
        return;
    }
    CGFloat icon = self.symbol.length ? self.symbolSize : 0;
    if (!self.title.length) {
        symbol(self.symbol,
               NSMakeRect((self.bounds.size.width - icon) / 2, (self.bounds.size.height - icon) / 2,
                          icon, icon),
               foreground);
        return;
    }
    CGFloat textWidth =
        [self.title sizeWithAttributes:drawingAttributes(self.font, self.tint)].width;
    CGFloat content = textWidth + (icon ? icon + 6 : 0),
            x = self.alignLeft ? 4 : std::max(4., (self.bounds.size.width - content) / 2);
    if (icon)
        symbol(self.symbol, NSMakeRect(x, (self.bounds.size.height - icon) / 2, icon, icon),
               foreground);
    textIn(self.title,
           NSMakeRect(x + (icon ? icon + 6 : 0),
                      (self.bounds.size.height - self.font.pointSize - 3) / 2,
                      std::max(0., self.bounds.size.width - x - (icon ? icon + 6 : 0) - 3),
                      self.font.pointSize + 5),
           self.font.pointSize, foreground);
}
@end
@implementation SKSliderCell
- (void)drawBarInside:(NSRect)rect flipped:(BOOL)flipped {
    NSRect track = NSMakeRect(rect.origin.x, NSMidY(rect) - 3, rect.size.width, 6);
    [color(1, 1, 1, .18) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:track xRadius:3 yRadius:3] fill];
    track.size.width *=
        std::clamp((self.doubleValue - self.minValue) / (self.maxValue - self.minValue), 0., 1.);
    [mint() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:track xRadius:3 yRadius:3] fill];
}
@end
@implementation SKMeter
- (BOOL)isFlipped {
    return YES;
}
- (instancetype)initWithFrame:(NSRect)rect {
    if (self = [super initWithFrame:rect]) {
        self.peakButtons = [NSMutableArray array];
        for (int c = 0; c < 2; ++c) {
            SKActionButton *b = button(nil, @"−∞", 81);
            plain(b, nil);
            b.font = [NSFont monospacedDigitSystemFontOfSize:10 weight:NSFontWeightRegular];
            [b setAccessibilityLabel:c ? @"重置右声道峰值" : @"重置左声道峰值"];
            b.toolTip = @"清除峰值保持与削波灯";
            [self.peakButtons addObject:b];
            [self addSubview:b];
        }
    }
    return self;
}
- (void)refresh {
    for (int c = 0; c < 2; ++c) {
        auto b = self.peakButtons[c];
        b.target = self.owner;
        b.hidden = c >= self.owner->editor.state.audio.channels;
        b.title = self.owner->holds[c] > 0
                      ? [NSString stringWithFormat:@"%.1f", 20 * log10(self.owner->holds[c])]
                      : @"−∞";
        b.tint = self.owner->clipped[c] ? NSColor.systemRedColor : secondary();
        b.frame = NSMakeRect(160, c * 17, 39, 14);
        b.needsDisplay = YES;
    }
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)r {
    SKApp *o = self.owner;
    int lanes = o->editor.state.audio.channels;
    for (int c = 0; c < lanes; ++c) {
        double y = c * 17;
        label(lanes == 1 ? @"M" : c ? @"R" : @"L", NSMakePoint(0, y), 10, secondary(), YES);
        double db = o->meter[c] > 0 ? 20 * log10(o->meter[c]) : -96;
        for (int i = 0; i < 24; ++i) {
            BOOL on = double(i) / 24 < (db + 60) / 60;
            NSColor *segmentColor = on ? (i > 22   ? NSColor.systemRedColor
                                          : i > 19 ? NSColor.systemYellowColor
                                                   : mint())
                                       : color(1, 1, 1, .07);
            [segmentColor setFill];
            fill(NSMakeRect(14 + i * 6, y + 2, 4, 9));
        }
        [o->clipped[c] ? NSColor.systemRedColor : color(1, 1, 1, .09) setFill];
        fill(NSMakeRect(207, y + 2, 5, 9));
    }
    double y = lanes * 17 + 2;
    label(@"−60", NSMakePoint(0, y), 9, secondary(), YES);
    label(@"−12", NSMakePoint(92, y), 9, secondary(), YES);
    label(@"0 dBFS", NSMakePoint(177, y), 9, secondary(), YES);
}
@end
@implementation SKInspector
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)r {
    [panelColor() setFill];
    fill(self.bounds);
    SKRoot *root = self.owner.root;
    auto &a = self.owner->editor;
    auto section = [&](NSString *title, NSString *icon, double y) {
        symbol(icon, NSMakeRect(18, y, 14, 16), color(1, 1, 1, .75));
        label(title, NSMakePoint(40, y), 12, color(1, 1, 1, .75));
    };
    if (root.tabs.selectedSegment == 1) {
        section(@"标记列表", @"bookmark", 12);
        textIn(@"播放时按 M 标记当前位置。\n⌥← / ⌥→ 跳到前后标记。", NSMakeRect(18, 42, 244, 42),
               11, secondary(), NO, YES);
        for (size_t i = 0; i < a.state.audio.markers.size(); ++i) {
            double y = 96 + i * 58;
            [color(1, 1, 1, .035) setFill];
            [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(18, y, 244, 50) xRadius:5 yRadius:5]
                fill];
            symbol(@"bookmark.fill", NSMakeRect(27, y + 17, 11, 15), NSColor.systemOrangeColor);
            label(ns(timeText(a.state.audio.markers[i].frame / a.state.audio.rate)),
                  NSMakePoint(45, y + 28), 11, secondary(), YES);
        }
        label(@"临时定位标记，仅在本次编辑中使用。",
              NSMakePoint(18, 108 + a.state.audio.markers.size() * 58), 11, secondary());
        return;
    }
    section(@"时间选区", @"selection.pin.in.out", 12);
    textIn(@"全部声道", NSMakeRect(200, 13, 62, 18), 10, secondary(), NO, NO, NSTextAlignmentRight);
    for (int i = 0; i < 3; ++i)
        label(@[ @"起点", @"终点", @"长度" ][i], NSMakePoint(18, 81 + i * 33), 12, secondary());
    label(root.units.selectedSegment == 1 ? @"单位：样本帧 · 终点不包含在选区内"
                                          : @"时:分:秒，可直接输入秒数 · 回车确认",
          NSMakePoint(18, 211), 10, secondary());
    line(NSMakePoint(18, 240), NSMakePoint(262, 240), color(1, 1, 1, .1));
    section(@"音量与处理", @"slider.horizontal.3", 258);
    NSColor *tint = a.state.selection.empty() ? NSColor.systemOrangeColor : mint();
    Range range = a.effective();
    NSString *duration = range.size() > 0 && range.size() / a.state.audio.rate < .001
                             ? [NSString stringWithFormat:@"%lld 样本帧", range.size()]
                             : ns(timeText(range.size() / a.state.audio.rate));
    [color(1, 1, 1, .04) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(18, 286, 244, 30) xRadius:5 yRadius:5]
        fill];
    symbol(a.state.selection.empty() ? @"waveform" : @"selection.pin.in.out",
           NSMakeRect(26, 294, 13, 13), tint);
    label([NSString stringWithFormat:@"%@ · %@",
                                     a.state.selection.empty() ? @"处理整段" : @"处理选区",
                                     duration],
          NSMakePoint(45, 294), 11, tint);
    textIn(@"选中片段后，滚轮调小旋钮音量，旁边可填过渡毫秒数；点别处完成，两侧自动平滑衔接。",
           NSMakeRect(18, 330, 244, 72), 12, secondary(), NO, YES);
    textIn(@"拖出选区：WAV · 48 kHz · 24-bit · 立体声\n首尾自动加 15 ms 淡入淡出",
           NSMakeRect(18, 394, 244, 42), 11, secondary(), NO, YES);
    textIn(@"音量修改可撤销 · Shift + 滚轮精调\n淡入 / 淡出需先选择范围。",
           NSMakeRect(18, 477, 244, 42), 11, secondary(), NO, YES);
}
@end
@implementation SKBusyOverlay
- (BOOL)isFlipped {
    return YES;
}
- (instancetype)initWithFrame:(NSRect)frame {
    if (self = [super initWithFrame:frame]) {
        self.spinner = [[NSProgressIndicator alloc] initWithFrame:NSZeroRect];
        self.spinner.style = NSProgressIndicatorStyleSpinning;
        self.spinner.controlSize = NSControlSizeLarge;
        [self addSubview:self.spinner];
        self.importBar = [[NSProgressIndicator alloc] initWithFrame:NSZeroRect];
        self.importBar.indeterminate = NO;
        self.importBar.minValue = 0;
        self.importBar.maxValue = 100;
        [self addSubview:self.importBar];
        self.cancelImport =
            [NSButton buttonWithTitle:@"取消导入" target:nil action:@selector(cancelMusicImport:)];
        [self addSubview:self.cancelImport];
    }
    return self;
}
- (void)layout {
    [super layout];
    self.spinner.frame = NSMakeRect(NSMidX(self.bounds) - 16, NSMidY(self.bounds) - 34, 32, 32);
    self.importBar.frame = NSMakeRect(NSMidX(self.bounds) - 130, NSMidY(self.bounds) + 43, 260, 8);
    self.cancelImport.frame =
        NSMakeRect(NSMidX(self.bounds) - 55, NSMidY(self.bounds) + 65, 110, 28);
}
- (void)drawRect:(NSRect)r {
    [color(0, 0, 0, .32) setFill];
    fill(self.bounds);
    NSRect card = NSMakeRect(NSMidX(self.bounds) - 150, NSMidY(self.bounds) - 65, 300,
                             self.owner.importing ? 175 : 130);
    [panelColor() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:card xRadius:14 yRadius:14] fill];
    textIn(self.owner.status ?: @"正在处理…",
           NSMakeRect(card.origin.x + 20, NSMidY(self.bounds) + 16, 260, 24), 13,
           NSColor.whiteColor, NO, NO, NSTextAlignmentCenter);
}
- (void)mouseDown:(NSEvent *)e {
}
@end
#include "QuickTools.inc"
@implementation SKRoot
- (BOOL)isFlipped {
    return YES;
}
- (instancetype)initWithOwner:(SKApp *)owner {
    if (self = [super initWithFrame:NSMakeRect(0, 0, 1280, 820)]) {
        self.owner = owner;
        self.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        self.selectedMarkerIndex = -1;
        self.fileLabel = field(@"未打开音频", 13);
        self.fileLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
        self.formatLabel = field(@"", 11);
        self.formatLabel.textColor = secondary();
        self.statusLabel = field(@"", 11);
        self.formatStatus = field(@"", 11);
        self.formatStatus.textColor = secondary();
        self.formatStatus.alignment = NSTextAlignmentRight;
        self.clockLabel = field(@"", 21);
        self.clockLabel.font = [NSFont monospacedDigitSystemFontOfSize:21 weight:NSFontWeightLight];
        self.playState = field(@"", 11);
        self.playState.textColor = secondary();
        self.monitorLabel = field(@"", 10);
        self.monitorLabel.textColor = secondary();
        self.monitorLabel.alignment = NSTextAlignmentCenter;
        for (NSView *v in @[
                 self.fileLabel, self.formatLabel, self.statusLabel, self.formatStatus,
                 self.clockLabel, self.playState, self.monitorLabel
             ])
            [self addSubview:v];
        self.saveButtons = [NSMutableArray array];
        for (NSArray *p in @[
                 @[ @"写入并覆盖原文件", @15, @"checkmark.circle" ],
                 @[ @"保存为副本", @16, @"doc.on.doc" ],
                 @[ @"删除源文件并保存为 WAV", @14, @"arrow.triangle.2.circlepath" ]
             ]) {
            SKActionButton *b = button(owner, p[0], [p[1] integerValue]);
            b.symbol = p[2];
            [self.saveButtons addObject:b];
            [self addSubview:b];
        }
        self.notes = button(owner, @"", 70);
        plain(self.notes, @"exclamationmark.circle");
        ((SKActionButton *)self.notes).symbolSize = 18;
        self.notes.toolTip = @"使用建议 · 关闭即保存";
        [self.notes setAccessibilityLabel:@"使用建议"];
        [self addSubview:self.notes];
        self.quickTools = [[SKQuickTools alloc] initWithFrame:NSZeroRect];
        self.quickTools.owner = owner;
        [self addSubview:self.quickTools];
        self.toolButtons = [NSMutableArray array];
        for (NSArray *p in @[
                 @[ @"撤销", @20, @"arrow.uturn.backward" ],
                 @[ @"重做", @21, @"arrow.uturn.forward" ], @[ @"剪切", @22, @"scissors" ],
                 @[ @"复制", @23, @"doc.on.doc" ], @[ @"粘贴", @24, @"doc.on.clipboard" ],
                 @[ @"删除", @26, @"delete.left" ], @[ @"裁剪", @27, @"crop" ],
                 @[ @"淡入", @40, @"chart.line.uptrend.xyaxis" ],
                 @[ @"淡出", @41, @"chart.line.downtrend.xyaxis" ],
                 @[ @"归一化", @42, @"waveform.path" ]
             ]) {
            SKActionButton *b = button(owner, p[0], [p[1] integerValue]);
            b.symbol = p[2];
            b.appearanceKind = 2;
            [self.toolButtons addObject:b];
            [self addSubview:b];
        }
        self.wave = [[SKWave alloc] initWithFrame:NSZeroRect];
        self.wave.owner = owner;
        self.overview = [[SKWave alloc] initWithFrame:NSZeroRect];
        self.overview.owner = owner;
        self.overview.overview = YES;
        self.overview.wantsLayer = YES;
        self.overview.layer.cornerRadius = 6;
        self.overview.layer.masksToBounds = YES;
        [self addSubview:self.wave];
        [self addSubview:self.overview];
        self.transportButtons = [NSMutableArray array];
        for (NSArray *p in @[
                 @[ @"回到开头", @37, @"backward.end.fill" ], @[ @"播放", @30, @"play.fill" ],
                 @[ @"暂停播放", @35, @"pause.fill" ], @[ @"开始录音", @32, @"record.circle" ],
                 @[ @"开启循环", @33, @"repeat" ]
             ]) {
            SKActionButton *b = button(owner, @"", [p[1] integerValue]);
            plain(b, p[2]);
            b.toolTip = p[0];
            [b setAccessibilityLabel:p[0]];
            [self.transportButtons addObject:b];
            [self addSubview:b];
        }
        ((SKActionButton *)self.transportButtons[1]).appearanceKind = 3;
        ((SKActionButton *)self.transportButtons[1]).symbolSize = 17;
        ((SKActionButton *)self.transportButtons[3]).symbolSize = 23;
        ((SKActionButton *)self.transportButtons[3]).tint = NSColor.systemRedColor;
        self.tabs =
            [NSSegmentedControl segmentedControlWithLabels:@[ @"选区", @"标记 · 0", @"Key 识别" ]
                                              trackingMode:NSSegmentSwitchTrackingSelectOne
                                                    target:owner
                                                    action:@selector(tabChanged:)];
        self.tabs.selectedSegment = 0;
        self.tabs.segmentStyle = NSSegmentStyleRounded;
        [self.tabs setAccessibilityLabel:@"编辑面板"];
        [self addSubview:self.tabs];
        self.inspectorScroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
        self.inspectorScroll.drawsBackground = NO;
        self.inspectorScroll.hasVerticalScroller = YES;
        self.inspectorScroll.autohidesScrollers = YES;
        self.inspectorScroll.scrollerStyle = NSScrollerStyleOverlay;
        self.inspector = [[SKInspector alloc] initWithFrame:NSMakeRect(0, 0, 280, 530)];
        self.inspector.owner = owner;
        self.inspectorScroll.documentView = self.inspector;
        [self addSubview:self.inspectorScroll];
        self.selectionControls = [NSMutableArray array];
        self.markerControls = [NSMutableArray array];
        self.units = [NSSegmentedControl segmentedControlWithLabels:@[ @"时间", @"样本" ]
                                                       trackingMode:NSSegmentSwitchTrackingSelectOne
                                                             target:owner
                                                             action:@selector(unitsChanged:)];
        self.units.selectedSegment = 0;
        self.units.segmentStyle = NSSegmentStyleRounded;
        self.units.frame = NSMakeRect(18, 39, 104, 26);
        [self.units setAccessibilityLabel:@"时间单位"];
        [self.selectionControls addObject:self.units];
        self.timeFields = [NSMutableArray array];
        for (NSString *name in @[ @"起点", @"终点", @"长度" ]) {
            NSTextField *f = [[NSTextField alloc]
                initWithFrame:NSMakeRect(78, 77 + self.timeFields.count * 33, 184, 24)];
            f.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular];
            f.alignment = NSTextAlignmentRight;
            f.bezelStyle = NSTextFieldRoundedBezel;
            f.target = owner;
            f.action = @selector(selectionChanged:);
            f.tag = self.timeFields.count;
            [f setAccessibilityLabel:[@"选区" stringByAppendingString:name]];
            [self.timeFields addObject:f];
            [self.selectionControls addObject:f];
        }
        self.editButtons = [NSMutableArray array];
        for (NSArray *p in @[
                 @[ @"", @51 ], @[ @"", @50 ], @[ @"全曲", @52 ], @[ @"选区", @53 ],
                 @[ @"全选", @25 ], @[ @"清除选区", @75 ], @[ @"静音", @43 ], @[ @"倒放", @44 ],
                 @[ @"反相", @45 ], @[ @"添加 · M", @34 ], @[ @"设置起止", @78 ]
             ]) {
            SKActionButton *b = button(owner, p[0], [p[1] integerValue]);
            [self.editButtons addObject:b];
            if (b.tag >= 50 && b.tag <= 53) {
                plain(b, b.tag == 51   ? @"minus.magnifyingglass"
                         : b.tag == 50 ? @"plus.magnifyingglass"
                                       : nil);
                b.font = [NSFont systemFontOfSize:11];
                b.tint = secondary();
                [self addSubview:b];
            } else if (b.tag == 34) {
                b.frame = NSMakeRect(187, 7, 75, 25);
                [self.markerControls addObject:b];
                [self.inspector addSubview:b];
            } else
                [self.selectionControls addObject:b];
        }
        self.editButtons[4].frame = NSMakeRect(18, 178, 48, 24);
        self.editButtons[5].frame = NSMakeRect(74, 178, 76, 24);
        self.editButtons[10].frame = NSMakeRect(186, 178, 76, 24);
        for (int i = 6; i <= 8; ++i)
            self.editButtons[i].frame = NSMakeRect(18 + (i - 6) * 60, 441, 50, 25);
        for (NSView *v in self.selectionControls)
            [self.inspector addSubview:v];
        self.follow =
            [NSButton checkboxWithTitle:@"跟随播放" target:owner action:@selector(followChanged:)];
        self.follow.font = [NSFont systemFontOfSize:11];
        self.follow.state = NSControlStateValueOn;
        [self addSubview:self.follow];
        self.amplitude = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        [self.amplitude
            addItemsWithTitles:@[ @"振幅 1×", @"振幅 2×", @"振幅 4×", @"振幅 8×", @"振幅 16×" ]];
        self.amplitude.bordered = NO;
        self.amplitude.font = [NSFont systemFontOfSize:11];
        self.amplitude.target = owner;
        self.amplitude.action = @selector(amplitudeChanged:);
        self.amplitude.toolTip = @"仅改变显示，不改变音量";
        [self addSubview:self.amplitude];
        self.meters = [[SKMeter alloc] initWithFrame:NSZeroRect];
        self.meters.owner = owner;
        self.meters.toolTip = @"源音频峰值，监听音量前 · 点击数字清除保持与削波灯";
        [self addSubview:self.meters];
        self.mute = button(owner, @"", 80);
        plain(self.mute, @"speaker.wave.2");
        [self.mute setAccessibilityLabel:@"监听静音"];
        self.mute.toolTip = @"监听静音，不影响保存";
        [self addSubview:self.mute];
        self.monitor = [[NSSlider alloc] initWithFrame:NSZeroRect];
        self.monitor.cell = [SKSliderCell new];
        self.monitor.minValue = 0;
        self.monitor.maxValue = 1;
        self.monitor.doubleValue = 1;
        self.monitor.target = owner;
        self.monitor.action = @selector(volumeChanged:);
        [self.monitor setAccessibilityLabel:@"监听音量"];
        [self addSubview:self.monitor];
        self.loudnessView = [[SKLoudnessView alloc] initWithFrame:NSZeroRect];
        self.loudnessView.owner = owner;
        [self addSubview:self.loudnessView];
        self.busyOverlay = [[SKBusyOverlay alloc] initWithFrame:self.bounds];
        self.busyOverlay.owner = owner;
        self.busyOverlay.hidden = YES;
        [self addSubview:self.busyOverlay];
    }
    return self;
}
- (void)layout {
    [super layout];
    double w = self.bounds.size.width, h = self.bounds.size.height, side = w - 386, t = h - 118;
    double x = w - 548;
    double quickWidth = self.quickTools.buttons.count * 50 + 30;
    double fileWidth = std::clamp(x - 196 - quickWidth - 36, 100., 360.);
    self.fileLabel.frame = NSMakeRect(196, 21, fileWidth, 21);
    self.formatLabel.frame = NSMakeRect(196, 44, fileWidth, 19);
    double quickStart = NSMaxX(self.fileLabel.frame) + 20;
    self.quickTools.frame = NSMakeRect(
        quickStart + std::max(0., (x - 12 - quickStart - quickWidth) / 2), 9, quickWidth, 56);
    double widths[] = {156, 112, 202};
    for (int i = 0; i < 3; ++i) {
        self.saveButtons[i].frame = NSMakeRect(x, 25, widths[i], 25);
        x += widths[i] + 12;
    }
    self.notes.frame = NSMakeRect(w - 40, 24, 22, 27);
    x = 14;
    for (int i = 0; i < 10; ++i) {
        if (i == 2 || i == 7)
            x += 16;
        self.toolButtons[i].frame = NSMakeRect(x, 84, 40, 43);
        x += 47;
    }
    self.overview.frame = NSMakeRect(16, 170, side - 32, 54);
    BOOL has = self.owner->editor.state.audio.frames() > 0;
    self.overview.hidden = !has;
    for (int i = 0; i < 4; ++i)
        self.editButtons[i].hidden = !has;
    self.follow.hidden = !has;
    self.amplitude.hidden = !has;
    BOOL showKeys =
        has && (self.owner->editor.state.audio.keys.analysed || self.owner.analysingKeys);
    self.keyLane.hidden = !showKeys;
    self.keyExecute.hidden = !showKeys;
    self.keyExecute.frame = NSMakeRect(side - 136, 142, 120, 26);
    self.keyLane.frame = NSMakeRect(0, 236, side, 34);
    double waveTop = has ? (showKeys ? 270 : 236) : 138;
    self.wave.frame = NSMakeRect(0, waveTop, side, std::max(100., t - waveTop - (has ? 40 : 0)));
    double zx[] = {18, 44, 74, 120};
    for (int i = 0; i < 4; ++i)
        self.editButtons[i].frame = NSMakeRect(zx[i], t - 31, i < 2 ? 16 : 40, 22);
    self.follow.frame = NSMakeRect(side - 185, t - 31, 96, 22);
    self.amplitude.frame = NSMakeRect(side - 91, t - 32, 82, 23);
    self.tabs.frame = NSMakeRect(side + 14, 150, 252, 25);
    self.inspectorScroll.frame = NSMakeRect(side, 186, 280, t - 186);
    self.loudnessView.frame = NSMakeRect(w - 106, 137, 106, t - 137);
    NSView *inspector = self.tabs.selectedSegment == 2 ? self.owner.keyInspector : self.inspector;
    if (inspector && self.inspectorScroll.documentView != inspector) {
        self.inspectorScroll.documentView = inspector;
        [self.inspectorScroll.contentView scrollToPoint:NSZeroPoint];
    }
    self.owner.keyInspector.frame = NSMakeRect(0, 0, 280, std::max(690., t - 186));
    self.inspector.frame = NSMakeRect(
        0, 0, 280,
        std::max(t - 186, self.tabs.selectedSegment == 0
                              ? 530.
                              : 140. + self.owner->editor.state.audio.markers.size() * 58));
    double tx[] = {22, 56, 117, 152, 193}, tw[] = {18, 44, 18, 24, 20};
    for (int i = 0; i < 5; ++i)
        self.transportButtons[i].frame = NSMakeRect(tx[i], t + 26, tw[i], 36);
    self.clockLabel.frame = NSMakeRect(248, t + 21, 240, 28);
    self.playState.frame = NSMakeRect(248, t + 54, 320, 20);
    self.meters.frame = NSMakeRect(w - 378, t + 22, 218, 54);
    self.mute.frame = NSMakeRect(w - 142, t + 29, 20, 24);
    self.monitor.frame = NSMakeRect(w - 115, t + 29, 93, 24);
    self.monitorLabel.frame = NSMakeRect(w - 142, t + 58, 120, 18);
    self.statusLabel.frame = NSMakeRect(30, h - 24, w - 250, 20);
    self.formatStatus.frame = NSMakeRect(w - 212, h - 24, 194, 20);
    self.busyOverlay.frame = self.bounds;
    BOOL branching = self.owner.branchWorkspace && !self.owner.branchApplying;
    for (NSView *view in @[ self.wave, self.tabs, self.inspectorScroll ])
        view.hidden = branching;
    for (NSView *view in self.toolButtons)
        view.hidden = branching;
    if (branching) {
        self.overview.hidden = self.keyLane.hidden = self.keyExecute.hidden = YES;
        self.follow.hidden = self.amplitude.hidden = YES;
        for (int i = 0; i < 4; ++i)
            self.editButtons[i].hidden = YES;
        self.owner.branchWorkspace.frame = NSMakeRect(0, 74, w - 106, t - 74);
        self.owner.branchMasterRack.frame = NSMakeRect(w - 106, 74, 106, 63);
    }
    self.owner.branchResultBanner.frame=NSMakeRect(18,80,std::max(340.,w-36),52);
    [self.wave updateKnob];
}
- (void)drawRect:(NSRect)r {
    [bg() setFill];
    fill(self.bounds);
    double w = self.bounds.size.width, h = self.bounds.size.height, side = w - 386, t = h - 118;
    [panelColor() setFill];
    fill(NSMakeRect(0, 0, w, 74));
    fill(NSMakeRect(side, 137, 280, t - 137));
    fill(NSMakeRect(0, t, w, 88));
    [[panelColor() colorWithAlphaComponent:.65] setFill];
    fill(NSMakeRect(0, 75, w, 62));
    [[panelColor() colorWithAlphaComponent:.5] setFill];
    if (self.owner->editor.state.audio.frames())
        fill(NSMakeRect(0, t - 40, side, 40));
    [color(0, 0, 0, .13) setFill];
    fill(NSMakeRect(0, h - 30, w, 30));
    [color(.40, .87, .74, .12) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(20, 17, 40, 40) xRadius:10 yRadius:10]
        fill];
    symbol(@"waveform", NSMakeRect(28, 25, 24, 24), mint());
    textIn(@"声刻", NSMakeRect(72, 21, 90, 23), 17, color(1, 1, 1, .9));
    auto brandingAttributes =
        drawingAttributes([NSFont systemFontOfSize:8 weight:NSFontWeightMedium], secondary());
    brandingAttributes[NSKernAttributeName] = @2;
    [@"WAVE STUDIO" drawAtPoint:NSMakePoint(72, 45) withAttributes:brandingAttributes];
    line(NSMakePoint(174, 23), NSMakePoint(174, 51), color(1, 1, 1, .1));
    if (self.owner->editor.dirty()) {
        [NSColor.systemOrangeColor setFill];
        [[NSBezierPath
            bezierPathWithOvalInRect:NSMakeRect(NSMaxX(self.fileLabel.frame) + 2, 29, 6, 6)] fill];
    }
    for (double x : {108., 359.})
        line(NSMakePoint(x, 93), NSMakePoint(x, 119), color(1, 1, 1, .1));
    if (!self.owner.branchWorkspace) textIn(@"空格 播放/停止 · , 暂停", NSMakeRect(w - 224, 101, 204, 18), 11, secondary(), NO, NO,
           NSTextAlignmentRight);
    if (self.owner->editor.state.audio.frames()) {
        label(@"全局总览", NSMakePoint(18, 149), 11, secondary());
        textIn(@"滚轮缩放 · 单击补偿线加点 · ⌥删点 · 选区拖出 WAV",
               NSMakeRect(150, 149, side - (self.keyExecute.hidden ? 168 : 296), 18), 11,
               secondary(), NO, NO, NSTextAlignmentRight);
        line(NSMakePoint(0, 235), NSMakePoint(side, 235), color(1, 1, 1, .07));
    }
    for (double y : {74., 137., t, h - 30})
        line(NSMakePoint(0, y), NSMakePoint(w, y), color(1, 1, 1, .08));
    line(NSMakePoint(side, 137), NSMakePoint(side, t), color(1, 1, 1, .12));
    line(NSMakePoint(230, t + 26), NSMakePoint(230, t + 62), color(1, 1, 1, .1));
    [(self.owner.recording ? NSColor.systemRedColor : [mint() colorWithAlphaComponent:.7]) setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(18, h - 17, 5, 5)] fill];
}
- (void)refreshMarkers {
    auto &d = self.owner->editor.state.audio;
    NSMutableString *signature = [NSMutableString string];
    for (auto &m : d.markers)
        [signature appendFormat:@"%lld:%@\n", m.frame, ns(m.name)];
    if ([signature isEqualToString:self.markerSignature])
        return;
    self.markerSignature = signature;
    while (self.markerControls.count > 1) {
        [self.markerControls.lastObject removeFromSuperview];
        [self.markerControls removeLastObject];
    }
    for (size_t i = 0; i < d.markers.size(); ++i) {
        SKActionButton *b = button(self.owner, ns(d.markers[i].name), i);
        plain(b, nil);
        b.action = @selector(markerJump:);
        b.alignLeft = YES;
        b.frame = NSMakeRect(44, 100 + i * 58, 182, 22);
        [self.markerControls addObject:b];
        [self.inspector addSubview:b];
        SKActionButton *more = button(self.owner, @"", i);
        plain(more, @"ellipsis");
        more.action = @selector(markerMenu:);
        more.frame = NSMakeRect(234, 107 + i * 58, 20, 24);
        more.toolTip = @"标记菜单";
        [more setAccessibilityLabel:@"标记菜单"];
        [self.markerControls addObject:more];
        [self.inspector addSubview:more];
    }
    if (self.selectedMarkerIndex >= NSInteger(d.markers.size()))
        self.selectedMarkerIndex = -1;
}
- (void)refresh {
    auto &a = self.owner->editor;
    if (!self.keyLane) {
        self.keyLane = [[SKKeyLane alloc] initWithFrame:NSZeroRect];
        self.keyLane.owner = self.owner;
        [self addSubview:self.keyLane positioned:NSWindowBelow relativeTo:self.busyOverlay];
        self.keyExecute = button(self.owner, @"执行移调", 0);
        self.keyExecute.action = @selector(executeKeyTargets:);
        [self addSubview:self.keyExecute positioned:NSWindowBelow relativeTo:self.busyOverlay];
    }
    self.keyExecute.enabled = [self.owner canEdit] && !self.owner.analysingKeys &&
                              std::any_of(self.owner->editor.state.audio.keys.regions.begin(),
                                          self.owner->editor.state.audio.keys.regions.end(),
                                          [](auto &r) { return bool(r.target); });
    self.keyLane.needsDisplay = YES;
    self.fileLabel.stringValue = self.owner.fileName;
    self.fileLabel.toolTip = self.owner.fileName;
    [self.quickTools refresh];
    NSString *codec = self.owner->source ? ns(self.owner->source->label()) : @"WAV · 24-bit";
    self.formatLabel.stringValue =
        a.state.audio.frames()
            ? [NSString stringWithFormat:@"%@ · %@", ns(timeText(a.state.audio.seconds())), codec]
            : @"从文件打开，处理后直接保存";
    self.statusLabel.stringValue = self.owner.status ?: @"";
    self.formatStatus.stringValue =
        [NSString stringWithFormat:@"%.1f kHz · %@", a.state.audio.rate / 1000,
                                   a.state.audio.channels == 2 ? @"立体声" : @"单声道"];
    BOOL enabled = [self.owner canEdit], has = a.state.audio.frames() > 0,
         selected = !a.state.selection.empty();
    BOOL branchReady = self.owner.branchWorkspace && !self.owner.branchBusy && !self.owner.branchApplying;
    for (NSButton *b in self.saveButtons) {
        b.enabled = (enabled || branchReady) && has && (b.tag == 16 || bool(self.owner->source));
        if (b.tag == 15) {
            b.enabled = b.enabled && self.owner->source->canOverwrite();
            b.toolTip = self.owner->source && !self.owner->source->canOverwrite()
                            ? @"此来源仅用于导入，请保存为副本；⌘S 同样打开副本保存框。"
                            : @"写入并覆盖原文件";
        }
    }
    for (NSButton *b in self.toolButtons) {
        b.enabled = enabled && has;
        if (b.tag == 20)
            b.enabled = enabled && a.canUndo();
        if (b.tag == 21)
            b.enabled = enabled && a.canRedo();
        if (b.tag == 24)
            b.enabled = enabled && a.hasClipboard;
        if (b.tag == 22 || b.tag == 23 || b.tag == 26 || b.tag == 27 || b.tag == 40 || b.tag == 41)
            b.enabled = enabled && selected;
    }
    for (NSButton *b in self.editButtons)
        b.enabled = enabled && has;
    self.editButtons[3].enabled = enabled && selected;
    self.editButtons[5].enabled = enabled && selected;
    self.units.enabled = enabled;
    Frame values[] = {a.state.selection.begin, a.state.selection.end, a.state.selection.size()};
    for (int i = 0; i < 3; ++i) {
        self.timeFields[i].enabled = enabled && has;
        if (!self.timeFields[i].currentEditor)
            self.timeFields[i].stringValue = self.units.selectedSegment == 1
                                                 ? [NSString stringWithFormat:@"%lld", values[i]]
                                                 : preciseTime(values[i], a.state.audio.rate);
    }
    [self.tabs setLabel:[NSString stringWithFormat:@"标记 · %zu", a.state.audio.markers.size()]
             forSegment:1];
    [self refreshMarkers];
    BOOL markers = self.tabs.selectedSegment == 1;
    for (NSView *v in self.selectionControls)
        v.hidden = markers;
    for (NSView *v in self.markerControls) {
        v.hidden = !markers;
        if ([v isKindOfClass:NSControl.class])
            ((NSControl *)v).enabled = enabled && has;
    }
    self.wave.needsDisplay = YES;
    self.overview.needsDisplay = YES;
    self.inspector.needsDisplay = YES;
    self.needsDisplay = YES;
    self.needsLayout = YES;
    [self.wave updateKnob];
    self.busyOverlay.hidden = !self.owner.busy;
    self.busyOverlay.importBar.hidden = !self.owner.importing;
    self.busyOverlay.cancelImport.hidden = !self.owner.importing;
    self.busyOverlay.cancelImport.target = self.owner;
    self.busyOverlay.cancelImport.enabled = self.owner.importing &&
                                            self.owner->importCancellation &&
                                            !self.owner->importCancellation->load();
    if (self.owner.busy)
        [self.busyOverlay.spinner startAnimation:nil];
    else
        [self.busyOverlay.spinner stopAnimation:nil];
    self.busyOverlay.needsDisplay = YES;
    [self refreshTransport];
}
- (void)refreshTransport {
    SKApp *o = self.owner;
    self.clockLabel.stringValue =
        ns(timeText(o.recording ? (o->capture ? o->capture->seconds() : 0)
                                : o.playhead / o->editor.state.audio.rate));
    auto r = o->editor.state.selection;
    double seconds = r.size() / o->editor.state.audio.rate;
    NSString *scope = r.empty()     ? @"从光标到末尾"
                      : seconds < 1 ? [NSString stringWithFormat:@"选区 %.2f ms", seconds * 1000]
                                    : [NSString stringWithFormat:@"选区 %.2f 秒", seconds];
    self.playState.stringValue = o.previewing  ? @"效果预听 · 未应用"
                                 : o.recording ? @"录音中"
                                 : o.playing   ? @"播放中"
                                 : o.paused    ? @"暂停 · 逗号继续"
                                               : [@"停止 · " stringByAppendingString:scope];
    self.playState.textColor = o.previewing ? mint() : secondary();
    SKActionButton *play = (SKActionButton *)self.transportButtons[1];
    BOOL branching = o.branchWorkspace != nil;
    BOOL transport = [o canEdit] || (branching && !o.branchBusy);
    play.symbol =
        o.playing || o.paused || (branching && o.branchBusy) ? @"stop.fill" : @"play.fill";
    play.enabled = ([o canEdit] || branching || (o.volumeCommitPending && (o.playing || o.paused))) && o->editor.state.audio.frames() > 0;
    [play setAccessibilityLabel:o.playing || o.paused ? @"停止播放" : @"播放"];
    SKActionButton *pause = (SKActionButton *)self.transportButtons[2];
    pause.enabled = (o.playing || o.paused) && (transport || o.volumeCommitPending);
    pause.tint = o.paused ? mint() : color(1, 1, 1, .85);
    SKActionButton *record = (SKActionButton *)self.transportButtons[3];
    record.enabled = !o.busy && !o.panelOpen;
    record.symbol = o.recording ? @"stop.circle.fill" : @"record.circle";
    ((SKActionButton *)self.transportButtons[4]).tint = o.loop ? mint() : secondary();
    self.transportButtons[0].enabled = transport && o->editor.state.audio.frames();
    self.transportButtons[4].enabled = !branching && transport && o->editor.state.audio.frames();
    if (branching && !o.playing && !o.paused)
        self.playState.stringValue =
            o.branchBusy ? @"分路 · 正在准备，空格停止" : @"分路模式 · 空格试听混合";
    ((SKActionButton *)self.mute).symbol = o.muted ? @"speaker.slash.fill" : @"speaker.wave.2";
    self.monitorLabel.stringValue =
        o.muted        ? @"监听已静音"
        : o.volume > 0 ? [NSString stringWithFormat:@"监听 %.1f dB", 20 * log10(o.volume)]
                       : @"监听 −∞ dB";
    for (NSView *v in self.transportButtons)
        v.needsDisplay = YES;
    self.mute.needsDisplay = YES;
    [self.meters refresh];
    self.loudnessView.needsDisplay = YES;
    self.wave.needsDisplay = YES;
}
- (void)mouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (e.clickCount == 2 && p.y < 74) {
        [self.owner.window maximize:nil];
        return;
    }
    [self.owner flushGain];
    [self.owner refresh];
    [self.window makeFirstResponder:self.wave];
}
@end
