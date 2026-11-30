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
@implementation SKApp (Plugins)
- (void)refreshPlugins:(id)sender {
    if (self.scanningPlugins)
        return;
    self.scanningPlugins = YES;
    [self.pluginsMenu removeAllItems];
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
                [self.pluginsMenu
                    addItem:[[NSMenuItem alloc] initWithTitle:@"已安装列表 · 暂不加载音频处理"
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
    a.informativeText = [NSString
        stringWithFormat:@"%@ · %@\n%@\n%@\n\n当前提供已安装插件列表，尚未加载到音频处理链。",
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
