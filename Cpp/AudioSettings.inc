static NSDictionary *routeDictionary(const AudioRoute &r) {
    return @{
        @"uid" : ns(r.uid),
        @"channels" : @(r.channels),
        @"left" : @(r.left),
        @"right" : @(r.right)
    };
}
static AudioRoute readRouteDictionary(id object) {
    if (![object isKindOfClass:NSDictionary.class])
        return {};
    NSDictionary *d = object;
    if (![d[@"uid"] isKindOfClass:NSString.class])
        return {};
    for (NSString *key in @[ @"channels", @"left", @"right" ])
        if (![d[key] isKindOfClass:NSNumber.class])
            return {};
    AudioRoute r{str(d[@"uid"]), [d[@"channels"] intValue], [d[@"left"] intValue],
                 [d[@"right"] intValue]};
    if (r.channels < 0 || r.channels > 2 || r.left < 0 || r.left > 1023 || r.right < 0 ||
        r.right > 1023)
        return {};
    return r;
}
@implementation SKApp (Settings)
- (NSURL *)preferencesURL {
    NSString *folder =
        self.renderPath
            ? self.renderPath.stringByDeletingLastPathComponent
            : [NSHomeDirectory()
                  stringByAppendingPathComponent:@"Library/Application Support/WaveStudio"];
    return [NSURL fileURLWithPath:[folder stringByAppendingPathComponent:@"audio-settings.plist"]];
}
- (void)loadPreferences {
    defaultTargetDo = -1;
    self.quickToolIDs = normalizedQuickTools(nil);
    NSDictionary *d = [NSDictionary dictionaryWithContentsOfURL:self.preferencesURL];
    if (![d[@"version"] isEqual:@1])
        return;
    self.quickToolIDs = normalizedQuickTools(d[@"quickTools"]);
    inputRoute = readRouteDictionary(d[@"input"]);
    outputRoute = readRouteDictionary(d[@"output"]);
    id target = d[@"defaultTargetDo"];
    if ([target isKindOfClass:NSNumber.class] && [target intValue] >= 0 && [target intValue] < 12)
        defaultTargetDo = [target intValue];
    id fade = d[@"gainFadeMS"];
    if ([fade isKindOfClass:NSNumber.class] && std::isfinite([fade doubleValue]) &&
        [fade doubleValue] >= 0 && [fade doubleValue] <= 5000)
        editor.gainFadeMS = [fade doubleValue];
}
- (void)savePreferences {
    NSURL *url = self.preferencesURL;
    NSError *error = nil;
    if (![[NSFileManager defaultManager] createDirectoryAtURL:url.URLByDeletingLastPathComponent
                                  withIntermediateDirectories:YES
                                                   attributes:nil
                                                        error:&error])
        throw std::runtime_error(str(error.localizedDescription));
    NSDictionary *d = @{
        @"version" : @1,
        @"input" : routeDictionary(inputRoute),
        @"output" : routeDictionary(outputRoute),
        @"gainFadeMS" : @(editor.gainFadeMS),
        @"defaultTargetDo" : @(defaultTargetDo),
        @"quickTools" : self.quickToolIDs ?: normalizedQuickTools(nil)
    };
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:d
                                                              format:NSPropertyListXMLFormat_v1_0
                                                             options:0
                                                               error:&error];
    if (!data || ![data writeToURL:url options:NSDataWritingAtomic error:&error])
        throw std::runtime_error(str(error.localizedDescription ?: @"音频设置未能保存。"));
}
- (void)gainFadeChanged:(id)sender {
    auto *f = self.root.wave.knob.fadeField;
    std::string text = inputText(f);
    try {
        size_t used = 0;
        double value = std::stod(text, &used);
        if (used != text.size() || !std::isfinite(value) || value < 0 || value > 5000)
            throw std::runtime_error("range");
        editor.gainFadeMS = value;
        f.textColor = NSColor.labelColor;
        self.root.wave.needsDisplay = YES;
        self.root.overview.needsDisplay = YES;
    } catch (...) {
        f.textColor = NSColor.systemOrangeColor;
        return; // Keep last valid value until editing ends.
    }
    try {
        [self savePreferences];
    } catch (const std::exception &e) {
        self.status = ns(e.what());
    }
}
- (void)controlTextDidEndEditing:(NSNotification *)notification {
    if (notification.object == self.root.wave.knob.fadeField) {
        [self gainFadeChanged:notification.object];
        self.root.wave.knob.fadeField.stringValue =
            [NSString stringWithFormat:@"%g", editor.gainFadeMS];
        self.root.wave.knob.fadeField.textColor = NSColor.labelColor;
    }
}
- (void)configureOutput:(const AudioRoute &)route {
    auto resolved = resolveRoute(route, false);
    @try {
        [self.engine stop];
        AudioUnit unit = self.engine.outputNode.audioUnit;
        setOutputDevice(unit, resolved);
        AVAudioFormat *hardware = [self.engine.outputNode outputFormatForBus:0];
        if (hardware.sampleRate <= 0)
            throw std::runtime_error("输出声卡没有可用采样率。");
        AVAudioFormat *format =
            [[AVAudioFormat alloc] initStandardFormatWithSampleRate:hardware.sampleRate
                                                           channels:resolved.channels];
        [self.engine disconnectNodeOutput:self.engine.mainMixerNode];
        [self.engine connect:self.engine.mainMixerNode to:self.engine.outputNode format:format];
        setOutputChannels(unit, resolved);
        activeOutput = resolved.device.id;
    } @catch (NSException *exception) {
        throw std::runtime_error(str(exception.reason ?: @"无法连接播放设备。"));
    }
}
- (AudioRoute)draftRoute:(BOOL)input {
    auto *device = input ? self.inputDevice : self.outputDevice;
    auto *mode = input ? self.inputMode : self.outputMode;
    auto *left = input ? self.inputLeft : self.outputLeft;
    auto *right = input ? self.inputRight : self.outputRight;
    return {str(device.selectedItem.representedObject ?: @""), int(mode.indexOfSelectedItem),
            int(std::max<NSInteger>(0, left.indexOfSelectedItem)),
            int(right.numberOfItems <= 1 ? 1 : std::max<NSInteger>(0, right.indexOfSelectedItem))};
}
- (void)populateChannels:(BOOL)input route:(const AudioRoute &)route {
    auto *left = input ? self.inputLeft : self.outputLeft;
    auto *right = input ? self.inputRight : self.outputRight;
    auto *mode = input ? self.inputMode : self.outputMode;
    auto it = std::find_if(settingsDevices.begin(), settingsDevices.end(), [&](const auto &d) {
        return route.uid.empty() ? d.id == defaultDevice(input) : d.uid == route.uid;
    });
    int count = it == settingsDevices.end() ? 0 : input ? it->inputs : it->outputs;
    [left removeAllItems];
    [right removeAllItems];
    for (int c = 0; c < count; ++c) {
        NSString *title = [NSString stringWithFormat:@"%@ %d", input ? @"输入" : @"输出", c + 1];
        [left addItemWithTitle:title];
        [right addItemWithTitle:title];
    }
    if (count) {
        [left selectItemAtIndex:std::clamp(route.left, 0, count - 1)];
        [right selectItemAtIndex:std::clamp(route.right, 0, count - 1)];
    }
    left.enabled = count > 0;
    right.enabled = count > 1 && mode.indexOfSelectedItem != 1;
    mode.enabled = count > 0;
}
- (void)populateDevice:(BOOL)input route:(const AudioRoute &)route {
    auto *popup = input ? self.inputDevice : self.outputDevice;
    auto *mode = input ? self.inputMode : self.outputMode;
    [popup removeAllItems];
    NSString *defaultName = @"未连接";
    for (const auto &d : settingsDevices)
        if (d.id == defaultDevice(input))
            defaultName = ns(d.name);
    [popup addItemWithTitle:[NSString stringWithFormat:@"系统默认 · %@", defaultName]];
    popup.lastItem.representedObject = @"";
    NSInteger selected = 0;
    for (const auto &d : settingsDevices) {
        int count = input ? d.inputs : d.outputs;
        if (!count)
            continue;
        [popup addItemWithTitle:[NSString stringWithFormat:@"%@ · %d 通道", ns(d.name), count]];
        popup.lastItem.representedObject = ns(d.uid);
        if (d.uid == route.uid)
            selected = popup.numberOfItems - 1;
    }
    if (!route.uid.empty() && selected == 0) {
        [popup addItemWithTitle:@"已保存的设备 · 未连接"];
        popup.lastItem.representedObject = ns(route.uid);
        selected = popup.numberOfItems - 1;
    }
    [popup selectItemAtIndex:selected];
    [mode selectItemAtIndex:route.channels];
    [self populateChannels:input route:route];
}
- (void)reloadDevices:(id)sender {
    AudioRoute in = sender ? [self draftRoute:YES] : inputRoute;
    AudioRoute out = sender ? [self draftRoute:NO] : outputRoute;
    try {
        settingsDevices = audioDevices();
        [self populateDevice:YES route:in];
        [self populateDevice:NO route:out];
        self.settingsStatus.stringValue = @"单声道输出会合并左右声道；更改后点击应用。";
    } catch (const std::exception &e) {
        self.settingsStatus.stringValue = ns(e.what());
    }
}
- (void)settingsChanged:(id)sender {
    BOOL input = sender == self.inputDevice || sender == self.inputMode;
    auto route = [self draftRoute:input];
    if (sender == self.inputDevice || sender == self.outputDevice) {
        route.left = 0;
        route.right = 1;
    }
    [self populateChannels:input route:route];
    self.settingsStatus.stringValue = @"尚未应用 · 取消会保留原设置。";
}
- (void)showAudioSettings {
    if (![self canEdit])
        return;
    [self flushGain];
    [self stop];
    self.settingsPanel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 620, 490)
                                                    styleMask:NSWindowStyleMaskTitled
                                                      backing:NSBackingStoreBuffered
                                                        defer:NO];
    self.settingsPanel.title = @"音频设备与 I/O";
    self.settingsPanel.releasedWhenClosed = NO;
    auto *v = [[SKPitchView alloc] initWithFrame:NSMakeRect(0, 0, 620, 490)];
    self.settingsPanel.contentView = v;
    auto labelAt = [&](NSString *text, NSRect rect, double size) {
        auto *l = field(text, size);
        l.frame = rect;
        [v addSubview:l];
        return l;
    };
    labelAt(@"音频设备与 I/O", NSMakeRect(24, 439, 570, 28), 20);
    labelAt(@"只用于声刻的录音与播放，设置会在下次启动时保留。", NSMakeRect(24, 411, 570, 22), 12);
    auto popup = [&](NSRect r, NSString *accessibility) {
        auto *p = [[NSPopUpButton alloc] initWithFrame:r pullsDown:NO];
        [p setAccessibilityLabel:accessibility];
        [v addSubview:p];
        return p;
    };
    for (BOOL input : {YES, NO}) {
        double y = input ? 365 : 210;
        labelAt(input ? @"录音输入" : @"播放输出", NSMakeRect(24, y, 92, 24), 15);
        auto *dev = popup(NSMakeRect(128, y - 2, 468, 28), input ? @"录音声卡" : @"播放声卡");
        auto *mode =
            popup(NSMakeRect(128, y - 42, 190, 28), input ? @"录音声道模式" : @"播放声道模式");
        [mode addItemsWithTitles:@[ @"自动（单 / 双声道）", @"单声道", @"立体声" ]];
        labelAt(@"声道模式", NSMakeRect(24, y - 40, 92, 24), 12);
        labelAt(@"左 / 单声道", NSMakeRect(24, y - 80, 98, 24), 12);
        auto *l = popup(NSMakeRect(128, y - 82, 190, 28),
                        input ? @"录音左或单声道输入" : @"播放左或单声道输出");
        labelAt(@"右声道", NSMakeRect(342, y - 80, 65, 24), 12);
        auto *r =
            popup(NSMakeRect(412, y - 82, 184, 28), input ? @"录音右声道输入" : @"播放右声道输出");
        dev.target = mode.target = self;
        dev.action = mode.action = @selector(settingsChanged:);
        if (input) {
            self.inputDevice = dev;
            self.inputMode = mode;
            self.inputLeft = l;
            self.inputRight = r;
        } else {
            self.outputDevice = dev;
            self.outputMode = mode;
            self.outputLeft = l;
            self.outputRight = r;
        }
    }
    self.settingsStatus = labelAt(@"", NSMakeRect(24, 67, 570, 44), 12);
    self.settingsStatus.maximumNumberOfLines = 2;
    auto button = [&](NSString *title, double x, SEL action) {
        auto *b = [NSButton buttonWithTitle:title target:self action:action];
        b.frame = NSMakeRect(x, 20, 100, 32);
        [v addSubview:b];
        return b;
    };
    button(@"刷新设备", 24, @selector(reloadDevices:));
    button(@"取消", 382, @selector(cancelAudioSettings:)).keyEquivalent = @"\e";
    button(@"应用", 496, @selector(applyAudioSettings:)).keyEquivalent = @"\r";
    [self reloadDevices:nil];
    self.panelOpen = YES;
    [self.window beginSheet:self.settingsPanel completionHandler:nil];
    [self refresh];
}
- (void)cancelAudioSettings:(id)sender {
    [self.window endSheet:self.settingsPanel];
    [self.settingsPanel orderOut:nil];
    self.settingsPanel = nil;
    self.panelOpen = NO;
    [self.window makeFirstResponder:self.root.wave];
    [self refresh];
}
- (void)applyAudioSettings:(id)sender {
    auto in = [self draftRoute:YES], out = [self draftRoute:NO];
    auto oldIn = inputRoute, oldOut = outputRoute;
    try {
        // A Mac without an input can still choose a playback device.
        if (!in.uid.empty() || defaultDevice(true))
            (void)resolveRoute(in, true);
        [self configureOutput:out];
        inputRoute = in;
        outputRoute = out;
        [self savePreferences];
    } catch (const std::exception &e) {
        inputRoute = oldIn;
        outputRoute = oldOut;
        try {
            [self configureOutput:oldOut];
        } catch (...) {
        }
        self.settingsStatus.stringValue = ns(e.what());
        return;
    }
    self.status = @"音频设备与 I/O 已保存";
    [self cancelAudioSettings:nil];
}
@end
