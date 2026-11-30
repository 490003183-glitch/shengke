static NSString *referenceNoteName(NSInteger note) {
    static NSArray<NSString *> *names;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        names = @[ @"C", @"C♯", @"D", @"D♯", @"E", @"F", @"F♯", @"G", @"G♯", @"A", @"A♯", @"B" ];
    });
    return note >= 0 && note < 12 ? [names[note] stringByAppendingString:@"4"] : @"";
}
@implementation SKPiano
- (instancetype)initWithFrame:(NSRect)frame {
    if (self = [super initWithFrame:frame]) {
        self.pressedNote = -1;
        [self setAccessibilityLabel:@"单八度参考音键盘，C4 至 B4，A4 为 440 Hz"];
        self.toolTip = @"按住琴键试听，松开停止；可与音频同时播放，不修改音频或调性。使用当前监听音"
                       @"量和输出声卡。";
    }
    return self;
}
- (BOOL)isFlipped {
    return YES;
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
    return YES;
}
- (NSRect)whiteRect:(int)index {
    double width = self.bounds.size.width / 7;
    return NSMakeRect(index * width + .5, 17, width - 1, self.bounds.size.height - 18);
}
- (NSRect)blackRect:(int)index {
    static const int slots[] = {1, 2, 4, 5, 6};
    double width = self.bounds.size.width / 7;
    return NSMakeRect(slots[index] * width - width * .30, 17, width * .60,
                      (self.bounds.size.height - 18) * .62);
}
- (NSInteger)noteAt:(NSPoint)p {
    if (!NSPointInRect(p, self.bounds) || p.y < 17)
        return -1;
    static const int black[] = {1, 3, 6, 8, 10}, white[] = {0, 2, 4, 5, 7, 9, 11};
    for (int i = 0; i < 5; ++i)
        if (NSPointInRect(p, [self blackRect:i]))
            return black[i];
    for (int i = 0; i < 7; ++i)
        if (NSPointInRect(p, [self whiteRect:i]))
            return white[i];
    return -1;
}
- (void)drawRect:(NSRect)dirty {
    NSString *caption =
        self.pressedNote < 0
            ? @"参考音 · C4–B4 · 按住试听"
            : [NSString stringWithFormat:@"%@ · %.2f Hz%@", referenceNoteName(self.pressedNote),
                                         ReferenceTone::frequency(int(self.pressedNote)),
                                         self.owner.muted ? @" · 监听静音" : @""];
    textIn(caption, NSMakeRect(0, 0, self.bounds.size.width, 15), 10, secondary(), NO, NO,
           NSTextAlignmentLeft);
    static const int white[] = {0, 2, 4, 5, 7, 9, 11}, black[] = {1, 3, 6, 8, 10};
    for (int i = 0; i < 7; ++i) {
        NSRect rect = [self whiteRect:i];
        [(self.pressedNote == white[i] ? mint() : color(.88, .90, .91)) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:3 yRadius:3] fill];
        textIn([referenceNoteName(white[i]) substringToIndex:1],
               NSMakeRect(rect.origin.x, NSMaxY(rect) - 18, rect.size.width, 15), 11,
               color(.12, .15, .16), NO, NO, NSTextAlignmentCenter);
    }
    for (int i = 0; i < 5; ++i) {
        NSRect rect = [self blackRect:i];
        [(self.pressedNote == black[i] ? color(.15, .57, .47) : color(.08, .10, .12)) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:2 yRadius:2] fill];
        NSString *name = referenceNoteName(black[i]);
        textIn([name substringToIndex:name.length - 1],
               NSMakeRect(rect.origin.x, NSMaxY(rect) - 16, rect.size.width, 14), 8,
               NSColor.whiteColor, NO, NO, NSTextAlignmentCenter);
    }
}
- (void)pressAt:(NSPoint)point {
    NSInteger note = [self noteAt:point];
    if (note == self.pressedNote)
        return;
    if (note < 0) {
        [self releaseNote];
        return;
    }
    if ([self.owner pressReferenceNote:note])
        self.pressedNote = note;
    else
        self.pressedNote = -1;
    self.needsDisplay = YES;
}
- (void)mouseDown:(NSEvent *)event {
    self.tracking = YES;
    [self pressAt:[self convertPoint:event.locationInWindow fromView:nil]];
}
- (void)mouseDragged:(NSEvent *)event {
    if (self.tracking) {
        [self pressAt:[self convertPoint:event.locationInWindow fromView:nil]];
        // Leaving the keyboard silences it; moving back while held can play another key.
        self.tracking = YES;
    }
}
- (void)mouseUp:(NSEvent *)event {
    [self releaseNote];
}
- (void)releaseNote {
    self.tracking = NO;
    if (self.pressedNote >= 0) {
        self.pressedNote = -1;
        self.needsDisplay = YES;
    }
    [self.owner releaseReferenceNote];
}
@end

@implementation SKApp (ReferenceKeyboard)
- (BOOL)pressReferenceNote:(NSInteger)note {
    if (note < 0 || note > 11 || ![self canEdit] || ![self keyInspectorVisible])
        return NO;
    try {
        @try {
            if (!self.referenceEngine) {
                self.referenceEngine = [AVAudioEngine new];
                referenceTone = std::make_shared<ReferenceTone>(48000);
                auto tone = referenceTone;
                AVAudioFormat *format =
                    [[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:1];
                self.referenceNode = [[AVAudioSourceNode alloc]
                    initWithFormat:format
                       renderBlock:^OSStatus(BOOL *silent, const AudioTimeStamp *,
                                             AVAudioFrameCount frames, AudioBufferList *data) {
                           if (!data->mNumberBuffers || !data->mBuffers[0].mData ||
                               data->mBuffers[0].mDataByteSize < frames * sizeof(float))
                               return kAudio_ParamError;
                           auto *output = static_cast<float *>(data->mBuffers[0].mData);
                           tone->render(output, frames);
                           *silent = NO;
                           return noErr;
                       }];
                [self.referenceEngine attachNode:self.referenceNode];
                [self.referenceEngine connect:self.referenceNode
                                           to:self.referenceEngine.mainMixerNode
                                       format:format];
            }
            if (!self.referenceEngine.running) {
                auto resolved = resolveRoute(outputRoute, false);
                auto *engine = self.referenceEngine;
                AudioUnit unit = engine.outputNode.audioUnit;
                setOutputDevice(unit, resolved);
                double rate = [engine.outputNode outputFormatForBus:0].sampleRate;
                if (rate <= 0)
                    throw std::runtime_error("参考音输出声卡没有可用采样率。");
                AVAudioFormat *format =
                    [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate
                                                                   channels:resolved.channels];
                [engine disconnectNodeOutput:engine.mainMixerNode];
                [engine connect:engine.mainMixerNode to:engine.outputNode format:format];
                setOutputChannels(unit, resolved);
                referenceDevice = resolved.device.id;
                NSError *error = nil;
                if (![engine startAndReturnError:&error])
                    throw std::runtime_error(str(error.localizedDescription));
            }
            referenceIdleTicks = 0;
            referenceTone->level(self.muted ? 0 : self.volume);
            referenceTone->press(int(note));
            return YES;
        } @catch (NSException *exception) {
            throw std::runtime_error(str(exception.reason ?: @"参考音无法播放。"));
        }
    } catch (const std::exception &e) {
        [self releaseReferenceNote];
        [self.referenceEngine stop];
        self.keyStatus.stringValue = ns(e.what());
        return NO;
    }
}
- (void)releaseReferenceNote {
    if (referenceTone)
        referenceTone->release();
}
- (void)updateReferenceAudio {
    if (!referenceTone || !self.referenceEngine.running)
        return;
    referenceTone->level(self.muted ? 0 : self.volume);
    if (![self keyInspectorVisible] || !NSApp.active || ![self canEdit])
        [self.keyPiano releaseNote];
    if (referenceTone->note() < 0) {
        if (++referenceIdleTicks > 8)
            [self.referenceEngine stop]; // Allow the release tail to render.
    } else {
        referenceIdleTicks = 0;
        if (!deviceAvailable(referenceDevice) ||
            (outputRoute.uid.empty() && defaultDevice(false) != referenceDevice)) {
            [self.keyPiano releaseNote];
            [self.referenceEngine stop];
            self.keyStatus.stringValue = @"参考音输出设备已变化，请检查声卡设置。";
        }
    }
}
@end
