// One catalog drives the Tools menu and the user's persistent shortcut strip.
static NSArray<NSDictionary *> *quickToolCatalog() {
    return @[
        @{
            @"id" : @47,
            @"title" : @"识别调性（Key）…",
            @"short" : @"识别 Key",
            @"symbol" : @"pianokeys"
        },
        @{
            @"id" : @46,
            @"title" : @"执行转调…",
            @"short" : @"移调",
            @"symbol" : @"arrow.up.arrow.down"
        },
        @{
            @"id" : @48,
            @"title" : @"分路处理…",
            @"short" : @"分路",
            @"symbol" : @"slider.horizontal.3"
        }
    ];
}
static NSArray<NSNumber *> *normalizedQuickTools(id saved) {
    NSArray *all = [quickToolCatalog() valueForKey:@"id"];
    if (![saved isKindOfClass:NSArray.class])
        return all;
    NSMutableArray *result = [NSMutableArray array];
    for (id value in saved)
        if ([value isKindOfClass:NSNumber.class] && [all containsObject:value] &&
            ![result containsObject:value])
            [result addObject:value];
    return [result copy]; // An explicitly empty array stays empty across launches.
}
@implementation SKQuickToolButton
- (void)drawRect:(NSRect)rect {
    NSColor *foreground = self.enabled ? mint() : color(1, 1, 1, .25);
    [color(1, 1, 1, self.highlighted ? .18 : .07) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, .5, .5) xRadius:6 yRadius:6]
        fill];
    symbol(self.symbol, NSMakeRect(13, 5, 18, 19), foreground);
    textIn(self.title, NSMakeRect(1, 28, 42, 14), 10, foreground, NO, NO, NSTextAlignmentCenter);
}
- (NSMenu *)menuForEvent:(NSEvent *)event {
    NSMenu *menu = [NSMenu new];
    menu.autoenablesItems = NO;
    NSMenuItem *remove = [[NSMenuItem alloc] initWithTitle:@"移除快捷按钮"
                                                    action:@selector(toggleTool:)
                                             keyEquivalent:@""];
    remove.target = self.strip;
    remove.tag = self.tag;
    [menu addItem:remove];
    return menu;
}
@end
@implementation SKQuickTools
- (BOOL)isFlipped {
    return YES;
}
- (instancetype)initWithFrame:(NSRect)frame {
    if (self = [super initWithFrame:frame]) {
        self.buttons = [NSMutableArray array];
        self.customize = button(nil, @"", 0);
        plain(self.customize, @"plus");
        self.customize.target = self;
        self.customize.action = @selector(showCustomization:);
        self.customize.toolTip = @"自定义快捷按钮 · 勾选要显示的工具";
        [self.customize setAccessibilityLabel:@"自定义快捷按钮"];
        [self setAccessibilityLabel:@"快捷按钮区"];
        [self addSubview:self.customize];
    }
    return self;
}
- (void)refresh {
    NSArray *ids = self.owner.quickToolIDs ?: normalizedQuickTools(nil);
    if (![self.displayedIDs isEqualToArray:ids]) {
        for (NSButton *b in self.buttons)
            [b removeFromSuperview];
        [self.buttons removeAllObjects];
        for (NSNumber *identifier in ids) {
            for (NSDictionary *tool in quickToolCatalog()) {
                if (![tool[@"id"] isEqual:identifier])
                    continue;
                SKQuickToolButton *b = [[SKQuickToolButton alloc] initWithFrame:NSZeroRect];
                b.strip = self;
                b.title = tool[@"short"];
                b.symbol = tool[@"symbol"];
                b.tag = identifier.integerValue;
                b.bordered = NO;
                b.target = self;
                b.action = @selector(runTool:);
                b.toolTip = [tool[@"title"] stringByAppendingString:@" · 右键移除快捷按钮"];
                [b setAccessibilityLabel:tool[@"title"]];
                [self.buttons addObject:b];
                [self addSubview:b];
            }
        }
        self.displayedIDs = [ids copy];
        self.needsLayout = YES;
    }
    BOOL enabled = [self.owner canEdit] && self.owner->editor.state.audio.frames();
    for (NSButton *b in self.buttons)
        b.enabled = enabled;
}
- (void)layout {
    [super layout];
    for (NSUInteger i = 0; i < self.buttons.count; ++i)
        self.buttons[i].frame = NSMakeRect(i * 50, 6, 44, 44);
    self.customize.frame = NSMakeRect(self.buttons.count * 50, 14, 28, 28);
}
- (void)runTool:(id)sender {
    if (![self.owner canEdit] || !self.owner->editor.state.audio.frames())
        return;
    [self.window makeFirstResponder:self.owner.root.wave];
    [self.owner command:sender];
}
- (NSMenu *)customizationMenu {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"快捷按钮区"];
    menu.autoenablesItems = NO;
    for (NSDictionary *tool in quickToolCatalog()) {
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:tool[@"title"]
                                                      action:@selector(toggleTool:)
                                               keyEquivalent:@""];
        item.target = self;
        item.tag = [tool[@"id"] integerValue];
        item.state = [self.owner.quickToolIDs containsObject:tool[@"id"]] ? NSControlStateValueOn
                                                                          : NSControlStateValueOff;
        [menu addItem:item];
    }
    return menu;
}
- (NSMenu *)menuForEvent:(NSEvent *)event {
    return [self customizationMenu];
}
- (void)showCustomization:(id)sender {
    [[self customizationMenu] popUpMenuPositioningItem:nil
                                            atLocation:NSMakePoint(NSMinX(self.customize.frame),
                                                                   NSMaxY(self.customize.frame))
                                                inView:self];
}
- (void)toggleTool:(id)sender {
    NSNumber *identifier = @([sender tag]);
    if (![[quickToolCatalog() valueForKey:@"id"] containsObject:identifier])
        return;
    NSArray *before = self.owner.quickToolIDs;
    NSMutableArray *updated = [before mutableCopy];
    if ([updated containsObject:identifier])
        [updated removeObject:identifier];
    else
        [updated addObject:identifier];
    self.owner.quickToolIDs = updated;
    try {
        [self.owner savePreferences];
    } catch (const std::exception &e) {
        self.owner.quickToolIDs = before;
        [self.owner error:ns(e.what())];
        return;
    }
    [self.owner refresh];
}
@end
