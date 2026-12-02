// Inventory only: never dlopen VST bundles or instantiate third-party Audio Units while scanning.
static NSString *fourCC(OSType value) {
    char text[5] = {char(value >> 24), char(value >> 16), char(value >> 8), char(value), 0};
    return [NSString stringWithCString:text encoding:NSMacOSRomanStringEncoding] ?: @"";
}
static NSArray<NSDictionary *> *pluginInventory(NSArray<NSString *> *roots,
                                                bool includeRegisteredAU) {
    NSMutableArray<NSDictionary *> *rows = [NSMutableArray array];
    NSMutableSet<NSString *> *seen = [NSMutableSet set];
    NSMutableDictionary<NSString *, NSString *> *auPaths = [NSMutableDictionary dictionary];
    for (NSString *root in roots) {
        NSDirectoryEnumerator<NSURL *> *entries =
            [[NSFileManager defaultManager] enumeratorAtURL:[NSURL fileURLWithPath:root]
                                 includingPropertiesForKeys:@[ NSURLIsDirectoryKey ]
                                                    options:NSDirectoryEnumerationSkipsHiddenFiles
                                               errorHandler:^BOOL(NSURL *url, NSError *error) {
                                                   return YES;
                                               }];
        for (NSURL *url in entries) {
            NSString *ext = url.pathExtension.lowercaseString;
            if (![@[ @"component", @"vst", @"vst3" ] containsObject:ext])
                continue;
            [entries skipDescendants];
            NSString *path = url.URLByResolvingSymlinksInPath.path;
            if ([seen containsObject:path])
                continue;
            [seen addObject:path];
            NSDictionary *info =
                [NSDictionary dictionaryWithContentsOfURL:
                                  [url URLByAppendingPathComponent:@"Contents/Info.plist"]]
                    ?: @{};
            NSString *name=info[@"CFBundleDisplayName"] ?: info[@"CFBundleName"] ?: url.lastPathComponent.stringByDeletingPathExtension;
            if (![name isKindOfClass:NSString.class])
                name = url.lastPathComponent.stringByDeletingPathExtension;
            NSString *version=[info[@"CFBundleShortVersionString"] description] ?: [info[@"CFBundleVersion"] description] ?: @"未知版本";
            NSString *identifier = [info[@"CFBundleIdentifier"] description] ?: @"";
            NSString *format = [ext isEqualToString:@"component"] ? @"AU" : ext.uppercaseString;
            if ([format isEqualToString:@"AU"]) {
                NSArray *components = [info[@"AudioComponents"] isKindOfClass:NSArray.class]
                                          ? info[@"AudioComponents"]
                                          : @[];
                for (NSDictionary *c in components)
                    if ([c isKindOfClass:NSDictionary.class]) {
                        NSString *key =
                            [NSString stringWithFormat:@"%@/%@/%@", c[@"type"], c[@"subtype"],
                                                       c[@"manufacturer"]];
                        auPaths[key] = path;
                    }
                if (includeRegisteredAU)
                    continue;
            }
            [rows addObject:@{
                @"name" : name,
                @"format" : format,
                @"version" : version,
                @"path" : path,
                @"identifier" : identifier
            }];
        }
    }
    if (includeRegisteredAU) {
        AudioComponentDescription filter{};
        AudioComponent component = nullptr;
        while ((component = AudioComponentFindNext(component, &filter))) {
            AudioComponentDescription desc{};
            if (AudioComponentGetDescription(component, &desc) != noErr)
                continue;
            if (desc.componentType != kAudioUnitType_Effect &&
                desc.componentType != kAudioUnitType_MusicEffect &&
                desc.componentType != kAudioUnitType_MusicDevice &&
                desc.componentType != kAudioUnitType_Generator)
                continue;
            CFStringRef raw = nullptr;
            if (AudioComponentCopyName(component, &raw) != noErr || !raw)
                continue;
            NSString *name = CFBridgingRelease(raw);
            UInt32 version = 0;
            AudioComponentGetVersion(component, &version);
            NSString *identifier = [NSString
                stringWithFormat:@"%@/%@/%@", fourCC(desc.componentType),
                                 fourCC(desc.componentSubType), fourCC(desc.componentManufacturer)];
            [rows addObject:@{
                @"name" : name,
                @"format" : @"AU",
                @"version" : [NSString stringWithFormat:@"%u.%u.%u", version >> 16,
                                                        (version >> 8) & 255, version & 255],
                @"path" : auPaths[identifier] ?: @"",
                @"identifier" : identifier
            }];
        }
    }
    [rows sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult format = [a[@"format"] compare:b[@"format"]];
        return format == NSOrderedSame ? [a[@"name"] localizedStandardCompare:b[@"name"]] : format;
    }];
    return rows;
}
// An insert picker has single-row choices and no row dragging. AppKit's drag-selection
// tracking otherwise autoscrolls a short list as the pointer approaches the clip edge.
@interface SKInsertTable : NSTableView
@end
@implementation SKInsertTable
- (void)mouseDown:(NSEvent *)event {
    NSInteger row = [self rowAtPoint:[self convertPoint:event.locationInWindow fromView:nil]];
    if (row < 0)
        return;
    [self.window makeFirstResponder:self];
    [self selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    if (event.clickCount == 2)
        [self sendAction:self.doubleAction to:self.target];
}
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == 36 || event.keyCode == 76)
        [self sendAction:self.doubleAction to:self.target];
    else
        [super keyDown:event];
}
@end
@implementation SKPluginBrowser
- (void)drawRect:(NSRect)dirty {
    [panelColor() setFill];
    fill(self.bounds);
}
- (instancetype)initWithOwner:(SKApp *)owner insertButton:(NSButton *)button {
    if (self = [super initWithFrame:NSMakeRect(0, 0, 640, 480)]) {
        self.owner = owner;
        self.insertButton = button;
        self.search = [[NSSearchField alloc] initWithFrame:NSMakeRect(18, 434, 604, 28)];
        self.search.placeholderString = @"搜索插件名称、格式或标识…";
        self.search.sendsSearchStringImmediately = YES;
        self.search.sendsWholeSearchString = NO;
        self.search.target = self;
        if (button) self.search.delegate = self;
        self.search.action = button ? nil : @selector(filterPlugins:);
        self.search.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
        [self addSubview:self.search];
        NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(18, 58, 604, 362)];
        scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        scroll.hasVerticalScroller = YES;
        scroll.borderType = NSBezelBorder;
        self.table = button ? [[SKInsertTable alloc] initWithFrame:scroll.bounds] : [[NSTableView alloc] initWithFrame:scroll.bounds];
        for (NSArray *column in @[
                 @[ @"name", @"插件", @350 ], @[ @"format", @"格式", @80 ],
                 @[ @"version", @"版本", @140 ]
             ]) {
            NSTableColumn *c = [[NSTableColumn alloc] initWithIdentifier:column[0]];
            c.title = column[1];
            c.width = [column[2] doubleValue];
            [self.table addTableColumn:c];
        }
        self.table.dataSource = self;
        self.table.delegate = self;
        self.table.rowHeight = 28;
        self.table.usesAlternatingRowBackgroundColors = YES;
        self.table.target = self;
        self.table.doubleAction = @selector(openSelected:);
        scroll.documentView = self.table;
        [self addSubview:scroll];
        self.summary = field(@"正在读取已安装插件…", 12);
        self.summary.frame = NSMakeRect(18, 20, 425, 22);
        self.summary.autoresizingMask = NSViewWidthSizable;
        self.summary.textColor = NSColor.secondaryLabelColor;
        [self addSubview:self.summary];
        if (button) {
            [self setFrameSize:NSMakeSize(640, 300)];
        } else {
            NSButton *info =
                [NSButton buttonWithTitle:@"查看信息…" target:self action:@selector(openSelected:)];
            info.frame = NSMakeRect(500, 16, 122, 30);
            info.autoresizingMask = NSViewMinXMargin;
            [self addSubview:info];
        }
    }
    return self;
}
- (void)filterPlugins:(id)sender {
    NSArray<NSString *> *tokens = [self.search.stringValue
        componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSDictionary *selected = [self selectedPlugin];
    NSMutableArray *matches = [NSMutableArray new];
    for (NSDictionary *row in self.rows) {
        if (self.insertButton && ![row[@"format"] isEqual:@"VST3"] &&
            !([row[@"format"] isEqual:@"AU"] && ([row[@"identifier"] hasPrefix:@"aufx/"] ||
                                                [row[@"identifier"] hasPrefix:@"aumf/"])))
            continue;
        NSString *format = [row[@"format"] isEqualToString:@"VST"] ? @"VST2" : row[@"format"];
        NSString *text =
            [NSString stringWithFormat:@"%@ %@ %@", row[@"name"], format, row[@"identifier"]];
        BOOL match = YES;
        for (NSString *token in tokens)
            if (token.length && ![text localizedStandardContainsString:token]) {
                match = NO;
                break;
            }
        if (!match && self.insertButton && self.search.stringValue.length>=2) {
            NSCharacterSet *separators=NSCharacterSet.alphanumericCharacterSet.invertedSet;
            NSString *needle=[[self.search.stringValue componentsSeparatedByCharactersInSet:separators] componentsJoinedByString:@""];
            NSString *name=[[row[@"name"] componentsSeparatedByCharactersInSet:separators] componentsJoinedByString:@""];
            match=needle.length>=2 && [name localizedStandardContainsString:needle];
        }
        if (match) [matches addObject:row];
    }
    BOOL newQuery = ![self.appliedQuery isEqualToString:self.search.stringValue];
    if (!newQuery && [self.visibleRows isEqualToArray:matches]) return;
    self.appliedQuery = self.search.stringValue;
    NSClipView *clip = self.table.enclosingScrollView.contentView;
    NSPoint previousOrigin = clip.bounds.origin;
    self.visibleRows = matches;
    [self.table reloadData];
    if (self.insertButton) {
        NSUInteger index = selected ? [matches indexOfObject:selected] : NSNotFound;
        BOOL hasQuery = [self.search.stringValue stringByTrimmingCharactersInSet:
                         NSCharacterSet.whitespaceAndNewlineCharacterSet].length > 0;
        if (index == NSNotFound && hasQuery && matches.count) index = 0;
        if (index == NSNotFound) {
            [self.table deselectAll:nil];
        } else {
            [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
            if (newQuery) [self.table scrollRowToVisible:index];
        }
        if (!newQuery) [clip scrollToPoint:previousOrigin];
        self.insertButton.enabled = [self selectedPlugin] != nil;
        self.summary.stringValue = matches.count ? [NSString stringWithFormat:@"%lu 个效果器", matches.count]
                                                 : @"没有匹配的效果器";
    } else {
        self.summary.stringValue = [NSString stringWithFormat:@"%lu / %lu 个插件 · 双击查看信息",
                                    matches.count, self.rows.count];
    }
    if (self.owner.scanningPlugins) self.summary.stringValue = @"正在读取已安装插件…";
}
- (NSDictionary *)selectedPlugin {
    NSInteger index = self.table.selectedRow;
    return index >= 0 && index < NSInteger(self.visibleRows.count) ? self.visibleRows[index] : nil;
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {
    self.insertButton.enabled = [self selectedPlugin] != nil;
}
- (void)controlTextDidChange:(NSNotification *)note {
    [self filterPlugins:nil];
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)command {
    if (command == @selector(insertNewline:)) {
        if (self.insertButton.enabled) [self.insertButton performClick:nil];
        return YES;
    }
    if (command != @selector(moveDown:) && command != @selector(moveUp:)) return NO;
    NSInteger count = self.visibleRows.count;
    if (count) {
        NSInteger index = std::clamp<NSInteger>(self.table.selectedRow + (command == @selector(moveDown:) ? 1 : -1), 0, count-1);
        [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
        [self.table scrollRowToVisible:index];
    }
    return YES;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    return self.visibleRows.count;
}
- (NSView *)tableView:(NSTableView *)tableView
    viewForTableColumn:(NSTableColumn *)column
                   row:(NSInteger)row {
    NSTextField *cell = [tableView makeViewWithIdentifier:column.identifier owner:self];
    if (!cell) {
        cell = field(@"", 12);
        cell.identifier = column.identifier;
    }
    NSString *value = self.visibleRows[row][column.identifier] ?: @"";
    if ([column.identifier isEqualToString:@"format"] && [value isEqualToString:@"VST"])
        value = @"VST2";
    cell.stringValue = value;
    return cell;
}
- (void)openSelected:(id)sender {
    NSDictionary *plugin = [self selectedPlugin];
    if (!plugin) return;
    if (self.insertButton) {
        [self.insertButton performClick:nil];
        return;
    }
    NSMenuItem *item = [NSMenuItem new];
    item.representedObject = plugin;
    [self.owner pluginInfo:item];
}
@end
static void addPluginListEntry(SKApp *owner) {
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:@"插件列表…"
                                                  action:@selector(showPluginList:)
                                           keyEquivalent:@""];
    item.target = owner;
    [owner.pluginsMenu addItem:item];
    [owner.pluginsMenu addItem:NSMenuItem.separatorItem];
}
@implementation SKApp (Plugins)
- (void)showPluginList:(id)sender {
    if (!self.pluginPanel) {
        self.pluginPanel = [[NSPanel alloc]
            initWithContentRect:NSMakeRect(0, 0, 640, 480)
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                NSWindowStyleMaskResizable
                        backing:NSBackingStoreBuffered
                          defer:NO];
        self.pluginPanel.title = @"插件列表";
        self.pluginPanel.releasedWhenClosed = NO;
        self.pluginPanel.contentMinSize = NSMakeSize(500, 320);
        self.pluginBrowser = [[SKPluginBrowser alloc] initWithOwner:self insertButton:nil];
        self.pluginPanel.contentView = self.pluginBrowser;
        [self.pluginPanel center];
    }
    self.pluginBrowser.rows = self.installedPlugins ?: @[];
    [self.pluginBrowser filterPlugins:nil];
    [self.pluginPanel makeKeyAndOrderFront:nil];
    [self.pluginPanel makeFirstResponder:self.pluginBrowser.search];
}
- (void)refreshPlugins:(id)sender {
    if (self.scanningPlugins)
        return;
    self.scanningPlugins = YES;
    [self.pluginsMenu removeAllItems];
    addPluginListEntry(self);
    [self.pluginBrowser filterPlugins:nil];
    NSMenuItem *loading =
        [[NSMenuItem alloc] initWithTitle:@"正在读取已安装插件…" action:nil keyEquivalent:@""];
    [self.pluginsMenu addItem:loading];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        @autoreleasepool {
            NSArray *rows = pluginInventory(
                @[
                    @"/Library/Audio/Plug-Ins",
                    [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Audio/Plug-Ins"]
                ],
                true);
            dispatch_async(dispatch_get_main_queue(), ^{
                self.installedPlugins = rows;
                self.scanningPlugins = NO;
                [self.pluginsMenu removeAllItems];
                addPluginListEntry(self);
                if (!self.pluginInsertBrowser.rows.firstObject[@"effect"]) {
                    self.pluginInsertBrowser.rows = rows;
                    [self.pluginInsertBrowser filterPlugins:nil];
                }
                self.pluginBrowser.rows = rows;
                [self.pluginBrowser filterPlugins:nil];
                for (NSString *format in @[ @"AU", @"VST3", @"VST" ]) {
                    NSMenu *list = [[NSMenu alloc] initWithTitle:format];
                    for (NSDictionary *row in rows)
                        if ([row[@"format"] isEqualToString:format]) {
                            NSMenuItem *item =
                                [[NSMenuItem alloc] initWithTitle:row[@"name"]
                                                           action:@selector(pluginInfo:)
                                                    keyEquivalent:@""];
                            item.target = self;
                            item.representedObject = row;
                            [list addItem:item];
                        }
                    NSInteger count = list.numberOfItems;
                    if (!count)
                        [list addItem:[[NSMenuItem alloc] initWithTitle:@"未发现插件"
                                                                 action:nil
                                                          keyEquivalent:@""]];
                    NSString *title = [NSString
                        stringWithFormat:@"%@ · %ld",
                                         [format isEqualToString:@"VST"] ? @"VST2" : format,
                                         (long)count];
                    NSMenuItem *group =
                        [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
                    group.submenu = list;
                    [self.pluginsMenu addItem:group];
                }
                [self.pluginsMenu addItem:NSMenuItem.separatorItem];
                NSMenuItem *refresh = [[NSMenuItem alloc] initWithTitle:@"刷新插件列表"
                                                                 action:@selector(refreshPlugins:)
                                                          keyEquivalent:@""];
                refresh.target = self;
                [self.pluginsMenu addItem:refresh];
                [self.pluginsMenu addItem:[[NSMenuItem alloc]
                                              initWithTitle:@"AU / VST3 效果器可插入各轨或 Master"
                                                     action:nil
                                              keyEquivalent:@""]];
            });
        }
    });
}
- (void)pluginInfo:(NSMenuItem *)sender {
    NSDictionary *row = sender.representedObject;
    if (!row)
        return;
    NSAlert *a = [NSAlert new];
    a.messageText = row[@"name"];
    a.informativeText =
        [NSString stringWithFormat:@"%@ · %@\n%@\n%@\n\nAU / VST3 音频效果器可在「分路处理」的 "
                                   @"各轨或 Master 通过＋插入。VST2 当前仅列出。",
                                   row[@"format"], row[@"version"], row[@"identifier"],
                                   [row[@"path"] length] ? row[@"path"] : @"系统注册的 Audio Unit"];
    [a addButtonWithTitle:@"关闭"];
    if ([row[@"path"] length])
        [a addButtonWithTitle:@"在 Finder 中显示"];
    if ([a runModal] == NSAlertSecondButtonReturn)
        [[NSWorkspace sharedWorkspace]
            activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:row[@"path"]] ]];
}
@end
