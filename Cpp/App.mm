#include "AudioFile.hpp"
#include "Core.hpp"
#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <optional>

using namespace sk;
static NSString *ns(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding]
               ?: @"";
}
static std::string str(NSString *s) {
    return s.UTF8String ?: "";
}
static NSColor *color(double r, double g, double b, double a = 1) {
    return [NSColor colorWithCalibratedRed:r green:g blue:b alpha:a];
}
static NSColor *mint() {
    return color(.40, .87, .74);
}
static NSColor *bg() {
    return color(.075, .09, .11);
}
static NSColor *panelColor() {
    return color(.105, .123, .145);
}
static void fill(NSRect rect) {
    NSRectFillUsingOperation(rect, NSCompositingOperationSourceOver);
}
static void label(NSString *s, NSPoint p, CGFloat size, NSColor *c, BOOL mono = NO) {
    [s drawAtPoint:p
        withAttributes:@{
            NSFontAttributeName : mono ? [NSFont monospacedSystemFontOfSize:size
                                                                     weight:NSFontWeightRegular]
                                       : [NSFont systemFontOfSize:size],
            NSForegroundColorAttributeName : c
        }];
}
static void line(NSPoint a, NSPoint b, NSColor *c, CGFloat width = 1) {
    [c setStroke];
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth = width;
    [p moveToPoint:a];
    [p lineToPoint:b];
    [p stroke];
}
@class SKApp, SKWave, SKRoot, SKKnob;
@interface SKWindow : NSWindow
@property(weak) SKApp *owner;
@property NSRect normalFrame;
- (void)maximize:(id)sender;
@end
@interface SKNotesView : NSTextView
@property(weak) SKApp *owner;
@end
@interface SKKnob : NSView
@property(weak) SKApp *owner;
@property CGFloat lastY;
@end
@interface SKWave : NSView <NSDraggingDestination, NSDraggingSource>
@property(weak) SKApp *owner;
@property BOOL overview;
@property SKKnob *knob;
@property NSPoint downPoint;
@property BOOL panning, edge, exportCandidate, selecting, draggingFile;
@property double originalStart, dragX;
@property Frame anchor;
@property NSTimer *autoScrollTimer;
- (Frame)frameAt:(double)x;
- (double)xAt:(double)frame;
- (void)updateKnob;
@end
@interface SKRoot : NSView
@property(weak) SKApp *owner;
@property SKWave *wave;
@property SKWave *overview;
@property NSTextField *fileLabel, *formatLabel, *statusLabel, *clockLabel, *playState, *meterLabel;
@property NSMutableArray<NSButton *> *toolButtons;
@property NSMutableArray<NSButton *> *saveButtons;
@property NSMutableArray<NSButton *> *transportButtons;
@property NSMutableArray<NSButton *> *editButtons;
@property NSMutableArray<NSTextField *> *timeFields;
@property NSPopUpButton *units;
@property NSPopUpButton *amplitude;
@property NSPopUpButton *markers;
@property NSButton *follow;
@property NSSlider *monitor;
@property NSButton *notes;
@property NSMutableArray<NSView *> *inspectorLabels;
- (instancetype)initWithOwner:(SKApp *)owner;
- (void)refresh;
- (void)refreshTransport;
@end
@interface SKPromise : NSObject <NSFilePromiseProviderDelegate> {
  @public
    Document audio;
    Range range;
    double gainDB;
}
@property NSString *filename;
@property(weak) SKApp *owner;
@end
@interface SKApp
    : NSObject <NSApplicationDelegate, NSWindowDelegate, NSMenuItemValidation, NSTextViewDelegate> {
  @public
    Editor editor;
    std::optional<Source> source;
    std::unique_ptr<Notes> notesStore;
    Document playback;
    Range playRange;
    Frame scheduled, origin;
    uint64_t generation;
    int outstanding;
    std::vector<Encoding> formats;
    float meter[2], holds[2];
    bool clipped[2];
}
@property SKWindow *window;
@property SKRoot *root;
@property NSPanel *workflow;
@property NSPanel *notesPanel;
@property NSTextView *notesText;
@property NSTextField *notesStatus;
@property AVAudioEngine *engine;
@property AVAudioPlayerNode *player;
@property AVAudioRecorder *recorder;
@property NSURL *recordingURL;
@property NSTimer *timer;
@property NSString *fileName;
@property NSString *status;
@property BOOL busy, playing, paused, recording, loop, muted, previewing, panelOpen, allowQuit,
    follow;
@property Frame playhead;
@property float volume;
@property NSInteger activeDrags;
@property NSURL *pendingURL;
@property(copy) void (^afterSave)(void);
@property NSSavePanel *savePanel;
@property NSPopUpButton *formatPicker;
@property NSString *previousExtension;
@property id keyMonitor;
@property id clickMonitor;
@property NSString *renderPath;
@property Frame keyboardAnchor, keyboardHead;
@property BOOL keyboardSelection;
- (void)command:(id)sender;
- (void)refresh;
- (BOOL)canEdit;
- (void)error:(NSString *)message;
- (void)stop;
- (void)playFrom:(Frame)start range:(Range)range document:(Document)document preview:(BOOL)preview;
- (void)fillPlayback;
- (void)select:(Range)range;
- (void)flushGain;
- (void)loadURL:(NSURL *)url;
- (void)openURL:(NSURL *)url;
- (BOOL)confirmDiscard:(void (^)(void))next;
- (void)saveCopy;
- (void)overwrite;
- (void)showNotes;
- (BOOL)saveNotes;
- (void)acceptDrop:(NSURL *)url;
- (void)perform:(NSString *)text task:(std::function<void()>)task completion:(void (^)(void))done;
- (void)editWith:(std::function<void(Editor &)>)action;
@end

#ifdef SK_UI_CHECKS
@interface SKApp (UIChecks)
- (void)runUIChecks;
@end
#endif

@implementation SKWindow
- (void)maximize:(id)sender {
    NSRect visible = self.screen.visibleFrame;
    if (NSEqualRects(self.frame, visible) && self.normalFrame.size.width > 0)
        [self setFrame:self.normalFrame display:YES animate:YES];
    else {
        self.normalFrame = self.frame;
        [self setFrame:visible display:YES animate:YES];
    }
}
- (void)zoom:(id)sender {
    [self maximize:sender];
}
- (void)sendEvent:(NSEvent *)event {
    if (event.type == NSEventTypeLeftMouseDown && event.clickCount == 2 &&
        event.locationInWindow.y > self.contentView.bounds.size.height) {
        [self maximize:nil];
        return;
    }
    [super sendEvent:event];
}
- (void)undo:(id)sender {
    [self.owner command:@20];
}
- (void)redo:(id)sender {
    [self.owner command:@21];
}
- (void)cut:(id)sender {
    [self.owner command:@22];
}
- (void)copy:(id)sender {
    [self.owner command:@23];
}
- (void)paste:(id)sender {
    [self.owner command:@24];
}
- (void)selectAll:(id)sender {
    [self.owner command:@25];
}
@end
@implementation SKNotesView
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    return [sender.draggingPasteboard.types containsObject:NSPasteboardTypeFileURL]
               ? NSDragOperationCopy
               : [super draggingEntered:sender];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSArray *urls = [sender.draggingPasteboard
        readObjectsForClasses:@[ NSURL.class ]
                      options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
    if (urls.count) {
        NSURL *url = urls.firstObject;
        NSString *ext = url.pathExtension.lowercaseString;
        if ([ext isEqualToString:@"md"] || [ext isEqualToString:@"markdown"]) {
            [self.owner acceptDrop:url];
            return YES;
        }
        return NO;
    }
    return [super performDragOperation:sender];
}
@end
@implementation SKKnob
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)dirty {
    auto &a = self.owner->editor;
    [color(.13, .20, .22) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 1, 1) xRadius:9
                                     yRadius:9] fill];
    [mint() setStroke];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(10, 9, 20, 20)] stroke];
    double angle = (a.pendingDB / 24) * 2.2 - 1.57;
    line(NSMakePoint(20, 19), NSMakePoint(20 + 7 * cos(angle), 19 + 7 * sin(angle)), mint(), 2);
    label([NSString stringWithFormat:@"%+.1f dB", a.pendingDB], NSMakePoint(39, 12), 12, mint(),
          YES);
}
- (void)scrollWheel:(NSEvent *)e {
    if (![self.owner canEdit])
        return;
    double step = e.hasPreciseScrollingDeltas ? .05 : .5;
    if (e.modifierFlags & NSEventModifierFlagShift)
        step *= .2;
    self.owner->editor.adjustGain(e.scrollingDeltaY * step);
    [self.owner refresh];
}
- (void)mouseDown:(NSEvent *)e {
    self.lastY = e.locationInWindow.y;
}
- (void)mouseDragged:(NSEvent *)e {
    if (![self.owner canEdit])
        return;
    self.owner->editor.adjustGain((e.locationInWindow.y - self.lastY) * .15);
    self.lastY = e.locationInWindow.y;
    [self.owner refresh];
}
@end
@implementation SKWave
- (instancetype)initWithFrame:(NSRect)r {
    if (self = [super initWithFrame:r]) {
        self.clipsToBounds = YES;
        [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
        self.knob = [[SKKnob alloc] initWithFrame:NSMakeRect(0, 0, 120, 40)];
        [self addSubview:self.knob];
    }
    return self;
}
- (BOOL)isFlipped {
    return YES;
}
- (BOOL)acceptsFirstResponder {
    return YES;
}
- (double)plotWidth {
    return std::max(1., self.bounds.size.width - 64);
}
- (double)start {
    return self.overview ? 0 : self.owner->editor.viewStart;
}
- (double)length {
    return self.overview ? std::max<Frame>(1, self.owner->editor.state.audio.frames())
                         : self.owner->editor.viewLength;
}
- (Frame)frameAt:(double)x {
    return std::clamp<Frame>(llround([self start] + (x - 48) / [self plotWidth] * [self length]), 0,
                             self.owner->editor.state.audio.frames());
}
- (double)xAt:(double)f {
    return 48 + (f - [self start]) / [self length] * [self plotWidth];
}
- (void)updateKnob {
    auto &a = self.owner->editor;
    double left = std::max(48., [self xAt:a.state.selection.begin]),
           right = std::min(self.bounds.size.width - 16, [self xAt:a.state.selection.end]);
    self.knob.owner = self.owner;
    self.knob.hidden = self.overview || a.state.selection.empty() || right <= left;
    self.knob.frame = NSMakeRect(
        std::clamp((left + right) / 2 - 60, 48., std::max(48., self.bounds.size.width - 136)), 36,
        120, 40);
    self.knob.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    [bg() setFill];
    fill(self.bounds);
    auto &a = self.owner->editor;
    auto &d = a.state.audio;
    double w = [self plotWidth], top = self.overview ? 3 : 34, bottom = self.bounds.size.height - 8;
    if (!d.frames()) {
        if (!self.overview) {
            label(@"直接从音频文件开始",
                  NSMakePoint(std::max(30., self.bounds.size.width / 2 - 125),
                              self.bounds.size.height / 2 - 25),
                  23, NSColor.labelColor);
            label(@"从 Finder 打开音频，或把文件拖到这里",
                  NSMakePoint(std::max(30., self.bounds.size.width / 2 - 133),
                              self.bounds.size.height / 2 + 14),
                  13, NSColor.secondaryLabelColor);
        }
        return;
    }
    if (!self.overview) {
        double desired = [self length] / d.rate * 90 / w,
               power = pow(10, floor(log10(std::max(.000001, desired)))), step = power;
        for (double f : {1., 2., 5., 10.})
            if (f * power >= desired) {
                step = f * power;
                break;
            }
        for (double t = ceil([self start] / d.rate / step) * step;
             t <= ([self start] + [self length]) / d.rate; t += step) {
            double x = [self xAt:t * d.rate];
            line(NSMakePoint(x, 26), NSMakePoint(x, bottom), color(1, 1, 1, .045));
            label(ns(timeText(t)), NSMakePoint(x + 4, 9), 10, NSColor.secondaryLabelColor, YES);
        }
    }
    double x1 = std::max(48., [self xAt:a.state.selection.begin]),
           x2 = std::min(self.bounds.size.width - 16, [self xAt:a.state.selection.end]);
    if (!self.overview && x2 > x1) {
        [color(.4, .87, .74, .12) setFill];
        fill(NSMakeRect(x1, top, x2 - x1, bottom - top));
        line(NSMakePoint(x1, top), NSMakePoint(x1, bottom), mint());
        line(NSMakePoint(x2, top), NSMakePoint(x2, bottom), mint());
    }
    int lanes = self.overview ? 1 : d.channels;
    double height = (bottom - top) / lanes;
    for (int c = 0; c < lanes; ++c) {
        double y = top + c * height, center = y + height / 2,
               amp = height * .39 * (self.overview ? 1 : a.scale);
        line(NSMakePoint(48, center), NSMakePoint(self.bounds.size.width - 16, center),
             color(1, 1, 1, .12));
        if (!self.overview) {
            label(d.channels == 1 ? @"MONO"
                  : c == 0        ? @"L"
                                  : @"R",
                  NSMakePoint(10, y + 12), 11, NSColor.secondaryLabelColor);
            for (double v : {-.5, .5})
                line(NSMakePoint(48, center - v * height * .39),
                     NSMakePoint(self.bounds.size.width - 16, center - v * height * .39),
                     color(1, 1, 1, .04));
        }
        NSColor *waveColor = c ? color(.43, .66, .94) : mint();
        [waveColor setStroke];
        NSBezierPath *path = [NSBezierPath bezierPath];
        path.lineWidth = 1.1;
        [NSGraphicsContext saveGraphicsState];
        [[NSBezierPath bezierPathWithRect:NSMakeRect(48, y + 3, w, height - 6)] addClip];
        if (!self.overview && [self length] / w < 1) {
            Frame first = std::max<Frame>(0, Frame([self start]) - 1),
                  last = std::min(d.frames(), Frame(ceil([self start] + [self length])) + 2);
            auto samples = d.samples({first, last});
            for (Frame f = first; f < last; ++f) {
                float v = samples[size_t(f - first) * d.channels + c] *
                          gainMultiplier(f, a.state.selection, a.pendingDB, d.rate);
                NSPoint p = NSMakePoint([self xAt:f], center - v * amp);
                if (f == first)
                    [path moveToPoint:p];
                else
                    [path lineToPoint:p];
            }
        } else
            for (int pixel = 0; pixel < int(w); ++pixel) {
                Frame first = std::clamp<Frame>(Frame([self start] + pixel / w * [self length]), 0,
                                                d.frames()),
                      last = std::min(d.frames(),
                                      std::max(first + 1, Frame([self start] +
                                                                (pixel + 1) / w * [self length])));
                if (first >= last)
                    continue;
                auto peak = d.peak({first, last}, c);
                if (self.overview && d.channels == 2)
                    peak.add(d.peak({first, last}, 1));
                float g =
                    gainMultiplier((first + last) / 2, a.state.selection, a.pendingDB, d.rate);
                double hi = std::clamp(center - peak.high * g * amp, y + 4, y + height - 4),
                       lo = std::clamp(center - peak.low * g * amp, y + 4, y + height - 4);
                [path moveToPoint:NSMakePoint(48 + pixel + .5, hi)];
                [path lineToPoint:NSMakePoint(48 + pixel + .5, std::max(hi + .6, lo))];
            }
        [path stroke];
        [NSGraphicsContext restoreGraphicsState];
    }
    for (auto &m : d.markers) {
        double x = [self xAt:m.frame];
        if (x >= 48 && x <= self.bounds.size.width - 16) {
            line(NSMakePoint(x, top), NSMakePoint(x, bottom), color(1, .6, .2, .6));
            if (!self.overview)
                label(ns(m.name), NSMakePoint(x + 4, top + 2), 10, NSColor.systemOrangeColor);
        }
    }
    if (self.overview) {
        double x = [self xAt:a.viewStart],
               width = a.viewLength / std::max<Frame>(1, d.frames()) * w;
        [color(.4, .87, .74, .1) setFill];
        fill(NSMakeRect(x, 2, std::max(3., width), self.bounds.size.height - 4));
        [mint() setStroke];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x, 2, std::max(3., width),
                                                            self.bounds.size.height - 4)
                                         xRadius:3
                                         yRadius:3] stroke];
    } else {
        double x = [self xAt:self.owner.playhead];
        if (x >= 48 && x <= self.bounds.size.width - 16)
            line(NSMakePoint(x, top), NSMakePoint(x, bottom), NSColor.whiteColor);
    }
    [self updateKnob];
}
- (void)mouseDown:(NSEvent *)event {
    if (![self.owner canEdit] || !self.owner->editor.state.audio.frames())
        return;
    [self.window makeFirstResponder:self];
    [self.owner flushGain];
    [self.owner stop];
    auto &a = self.owner->editor;
    self.downPoint = [self convertPoint:event.locationInWindow fromView:nil];
    self.dragX = self.downPoint.x;
    self.originalStart = a.viewStart;
    self.panning = (event.modifierFlags & NSEventModifierFlagOption) != 0;
    self.exportCandidate = NO;
    self.draggingFile = NO;
    self.selecting = NO;
    if (self.overview) {
        a.viewStart = [self frameAt:self.downPoint.x] - a.viewLength / 2;
        a.clampView();
        [self.owner refresh];
        return;
    }
    if (event.clickCount == 2) {
        [self.owner select:{0, a.state.audio.frames()}];
        return;
    }
    if (self.panning)
        return;
    Frame f = [self frameAt:self.downPoint.x];
    auto r = a.state.selection;
    self.edge = !r.empty() && ((event.modifierFlags & NSEventModifierFlagShift) ||
                               std::min(abs(self.downPoint.x - [self xAt:r.begin]),
                                        abs(self.downPoint.x - [self xAt:r.end])) <= 7);
    if (!self.edge && f >= r.begin && f < r.end && self.downPoint.y >= 34) {
        self.exportCandidate = YES;
        self.anchor = f;
        return;
    }
    self.anchor = self.edge ? (abs(f - r.begin) < abs(f - r.end) ? r.end : r.begin) : f;
    [self.owner select:{std::min(f, self.anchor), std::max(f, self.anchor)}];
    __weak SKWave *weak = self;
    self.autoScrollTimer = [NSTimer
        scheduledTimerWithTimeInterval:.03
                               repeats:YES
                                 block:^(NSTimer *t) {
                                     SKWave *s = weak;
                                     if (!s || !s.selecting || s.panning)
                                         return;
                                     double outside = s.dragX < 48 ? s.dragX - 48
                                                      : s.dragX > s.bounds.size.width - 16
                                                          ? s.dragX - s.bounds.size.width + 16
                                                          : 0;
                                     if (outside) {
                                         s.owner->editor.pan(
                                             std::clamp(outside / [s plotWidth], -.08, .08) *
                                             s.owner->editor.viewLength);
                                         Frame f = [s frameAt:s.dragX];
                                         [s.owner
                                             select:{std::min(f, s.anchor), std::max(f, s.anchor)}];
                                     }
                                 }];
}
- (void)mouseDragged:(NSEvent *)e {
    if (![self.owner canEdit] || self.draggingFile)
        return;
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    self.dragX = p.x;
    auto &a = self.owner->editor;
    if (self.exportCandidate) {
        if (hypot(p.x - self.downPoint.x, p.y - self.downPoint.y) < 6)
            return;
        SKPromise *delegate = [SKPromise new];
        delegate->audio = a.state.audio;
        delegate->range = a.state.selection;
        delegate->gainDB = a.pendingDB;
        delegate.owner = self.owner;
        NSString *base = self.owner.fileName.stringByDeletingPathExtension;
        delegate.filename = [NSString
            stringWithFormat:@"%@-%lld-%lld.wav", base,
                             (long long)llround(a.state.selection.begin / a.state.audio.rate *
                                                1000),
                             (long long)llround(a.state.selection.end / a.state.audio.rate * 1000)];
        NSFilePromiseProvider *provider =
            [[NSFilePromiseProvider alloc] initWithFileType:UTTypeWAV.identifier delegate:delegate];
        provider.userInfo = delegate;
        NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:provider];
        NSImage *icon = [NSImage imageWithSystemSymbolName:@"waveform"
                                  accessibilityDescription:@"导出 WAV 片段"];
        [item setDraggingFrame:NSMakeRect(p.x, p.y, 40, 40) contents:icon];
        self.draggingFile = YES;
        self.owner.activeDrags++;
        [self beginDraggingSessionWithItems:@[ item ] event:e source:self];
        return;
    }
    if (self.overview) {
        a.viewStart = [self frameAt:p.x] - a.viewLength / 2;
        a.clampView();
        [self.owner refresh];
    } else if (self.panning) {
        a.viewStart =
            self.originalStart - (p.x - self.downPoint.x) / [self plotWidth] * a.viewLength;
        a.clampView();
        [self.owner refresh];
    } else if (self.edge || abs(p.x - self.downPoint.x) >= 3 || self.selecting) {
        self.selecting = YES;
        Frame f = [self frameAt:p.x];
        [self.owner select:{std::min(f, self.anchor), std::max(f, self.anchor)}];
    }
}
- (void)mouseUp:(NSEvent *)e {
    [self.autoScrollTimer invalidate];
    self.autoScrollTimer = nil;
    if (self.exportCandidate && !self.draggingFile)
        [self.owner select:{self.anchor, self.anchor}];
    self.panning = NO;
    self.exportCandidate = NO;
    self.selecting = NO;
}
- (void)scrollWheel:(NSEvent *)e {
    if (![self.owner canEdit])
        return;
    auto &a = self.owner->editor;
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    double dx = e.scrollingDeltaX, dy = e.scrollingDeltaY;
    if ((e.modifierFlags & NSEventModifierFlagShift) || abs(dx) > abs(dy))
        a.pan((abs(dx) > abs(dy) ? dx : dy) / [self plotWidth] * a.viewLength);
    else {
        double fraction = std::clamp((p.x - 48) / [self plotWidth], 0., 1.);
        double anchor = self.overview ? fraction * a.state.audio.frames()
                                      : a.viewStart + fraction * a.viewLength;
        a.zoom(pow(2, std::clamp(dy * (e.hasPreciseScrollingDeltas ? .008 : .25), -2., 2.)),
               anchor);
    }
    [self.owner refresh];
}
- (void)magnifyWithEvent:(NSEvent *)e {
    if (![self.owner canEdit])
        return;
    self.owner->editor.zoom(std::max(.2, 1 + e.magnification),
                            [self frameAt:[self convertPoint:e.locationInWindow fromView:nil].x]);
    [self.owner refresh];
}
- (void)rightMouseDown:(NSEvent *)e {
    if (![self.owner canEdit])
        return;
    Frame f = [self frameAt:[self convertPoint:e.locationInWindow fromView:nil].x];
    [self.owner playFrom:f
                   range:{f, self.owner->editor.state.audio.frames()}
                document:self.owner->editor.state.audio
                 preview:NO];
}
- (void)draggingSession:(NSDraggingSession *)s
           endedAtPoint:(NSPoint)p
              operation:(NSDragOperation)o {
    self.owner.activeDrags--;
    self.draggingFile = NO;
    self.exportCandidate = NO;
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)s
    sourceOperationMaskForDraggingContext:(NSDraggingContext)c {
    return NSDragOperationCopy;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    return [self.owner canEdit] ? NSDragOperationCopy : NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSArray *urls = [sender.draggingPasteboard
        readObjectsForClasses:@[ NSURL.class ]
                      options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
    if (!urls.count)
        return NO;
    [self.owner acceptDrop:urls.firstObject];
    return YES;
}
@end

@implementation SKPromise
- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)p fileNameForType:(NSString *)type {
    return self.filename;
}
- (NSOperationQueue *)operationQueueForFilePromiseProvider:(NSFilePromiseProvider *)p {
    static NSOperationQueue *q;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        q = [NSOperationQueue new];
        q.maxConcurrentOperationCount = 1;
    });
    return q;
}
- (void)filePromiseProvider:(NSFilePromiseProvider *)p
          writePromiseToURL:(NSURL *)url
          completionHandler:(void (^)(NSError *))done {
    dispatch_async(dispatch_get_main_queue(), ^{
        self.owner.activeDrags++;
    });
    NSError *error = nil;
    try {
        auto clip = exportClip(audio, range, gainDB);
        writeAudio(clip, str(url.path), Encoding::pcm(48000, 2), nullptr, true);
    } catch (const std::exception &e) {
        error = [NSError errorWithDomain:@"Shengke"
                                    code:1
                                userInfo:@{NSLocalizedDescriptionKey : ns(e.what())}];
    }
    done(error);
    dispatch_async(dispatch_get_main_queue(), ^{
        self.owner.activeDrags--;
    });
}
@end

static NSTextField *field(NSString *text, CGFloat size) {
    NSTextField *f = [NSTextField labelWithString:text];
    f.font = [NSFont systemFontOfSize:size];
    f.lineBreakMode = NSLineBreakByTruncatingTail;
    return f;
}
static NSButton *button(SKApp *owner, NSString *title, NSInteger tag) {
    NSButton *b = [NSButton buttonWithTitle:title target:owner action:@selector(command:)];
    b.tag = tag;
    b.bezelStyle = NSBezelStyleRounded;
    b.font = [NSFont systemFontOfSize:12];
    return b;
}
@implementation SKRoot
- (BOOL)isFlipped {
    return YES;
}
- (instancetype)initWithOwner:(SKApp *)owner {
    if (self = [super initWithFrame:NSMakeRect(0, 0, 1280, 800)]) {
        self.owner = owner;
        self.wantsLayer = YES;
        self.layer.backgroundColor = bg().CGColor;
        self.fileLabel = field(@"未打开音频", 13);
        self.formatLabel = field(@"从文件打开，处理后直接保存", 11);
        self.formatLabel.textColor = NSColor.secondaryLabelColor;
        self.statusLabel = field(@"", 11);
        self.clockLabel = field(@"", 21);
        self.clockLabel.font = [NSFont monospacedSystemFontOfSize:21 weight:NSFontWeightLight];
        self.playState = field(@"", 11);
        self.playState.textColor = NSColor.secondaryLabelColor;
        self.meterLabel = field(@"L  −∞     R  −∞", 12);
        self.meterLabel.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
        for (NSView *v in @[
                 self.fileLabel, self.formatLabel, self.statusLabel, self.clockLabel,
                 self.playState, self.meterLabel
             ])
            [self addSubview:v];
        self.saveButtons = [NSMutableArray array];
        for (NSArray *pair in @[
                 @[ @"写入并覆盖原文件", @15 ], @[ @"保存为副本", @16 ],
                 @[ @"删除源文件并保存为 WAV", @14 ]
             ]) {
            NSButton *b = button(owner, pair[0], [pair[1] integerValue]);
            [self.saveButtons addObject:b];
            [self addSubview:b];
        }
        self.notes = button(owner, @"!", 70);
        self.notes.font = [NSFont systemFontOfSize:19 weight:NSFontWeightSemibold];
        self.notes.toolTip = @"使用建议 · 关闭即保存";
        [self.notes setAccessibilityLabel:@"使用建议"];
        [self addSubview:self.notes];
        self.toolButtons = [NSMutableArray array];
        for (NSArray *pair in @[
                 @[ @"↶ 撤销", @20 ], @[ @"↷ 重做", @21 ], @[ @"剪切", @22 ], @[ @"复制", @23 ],
                 @[ @"粘贴", @24 ], @[ @"删除", @26 ], @[ @"裁剪", @27 ], @[ @"淡入", @40 ],
                 @[ @"淡出", @41 ], @[ @"归一化", @42 ]
             ]) {
            NSButton *b = button(owner, pair[0], [pair[1] integerValue]);
            [self.toolButtons addObject:b];
            [self addSubview:b];
        }
        self.wave = [[SKWave alloc] initWithFrame:NSZeroRect];
        self.wave.owner = owner;
        self.overview = [[SKWave alloc] initWithFrame:NSZeroRect];
        self.overview.owner = owner;
        self.overview.overview = YES;
        [self addSubview:self.wave];
        [self addSubview:self.overview];
        self.transportButtons = [NSMutableArray array];
        for (NSArray *pair in @[
                 @[ @"|◀", @37 ], @[ @"▶", @30 ], @[ @"Ⅱ", @35 ], @[ @"●", @32 ], @[ @"循环", @33 ]
             ]) {
            NSButton *b = button(owner, pair[0], [pair[1] integerValue]);
            [self.transportButtons addObject:b];
            [self addSubview:b];
        }
        self.transportButtons[1].contentTintColor = mint();
        self.transportButtons[3].contentTintColor = NSColor.systemRedColor;
        self.editButtons = [NSMutableArray array];
        for (NSArray *pair in @[
                 @[ @"−", @51 ], @[ @"+", @50 ], @[ @"全曲", @52 ], @[ @"选区", @53 ],
                 @[ @"全选", @25 ], @[ @"清除选区", @75 ], @[ @"静音", @43 ], @[ @"倒放", @44 ],
                 @[ @"反相", @45 ], @[ @"添加标记", @34 ], @[ @"改名", @76 ], @[ @"删除标记", @77 ]
             ]) {
            NSButton *b = button(owner, pair[0], [pair[1] integerValue]);
            [self.editButtons addObject:b];
            [self addSubview:b];
        }
        self.timeFields = [NSMutableArray array];
        self.inspectorLabels = [NSMutableArray array];
        for (NSString *name in @[ @"起点", @"终点", @"长度" ]) {
            NSTextField *l = field(name, 12);
            [self.inspectorLabels addObject:l];
            [self addSubview:l];
            NSTextField *f = [[NSTextField alloc] initWithFrame:NSZeroRect];
            f.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
            f.alignment = NSTextAlignmentRight;
            f.target = owner;
            f.action = @selector(selectionChanged:);
            f.tag = self.timeFields.count;
            [f setAccessibilityLabel:[@"选区" stringByAppendingString:name]];
            [self.timeFields addObject:f];
            [self addSubview:f];
        }
        self.units = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        [self.units addItemsWithTitles:@[ @"时间", @"样本" ]];
        self.units.target = owner;
        self.units.action = @selector(unitsChanged:);
        [self addSubview:self.units];
        self.amplitude = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        [self.amplitude
            addItemsWithTitles:@[ @"振幅 1×", @"振幅 2×", @"振幅 4×", @"振幅 8×", @"振幅 16×" ]];
        self.amplitude.target = owner;
        self.amplitude.action = @selector(amplitudeChanged:);
        [self addSubview:self.amplitude];
        self.markers = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        self.markers.target = owner;
        self.markers.action = @selector(markerChosen:);
        [self addSubview:self.markers];
        self.monitor = [NSSlider sliderWithValue:1
                                        minValue:0
                                        maxValue:1
                                          target:owner
                                          action:@selector(volumeChanged:)];
        [self.monitor setAccessibilityLabel:@"监听音量"];
        [self addSubview:self.monitor];
        self.follow = [NSButton checkboxWithTitle:@"跟随播放"
                                           target:owner
                                           action:@selector(followChanged:)];
        self.follow.state = NSControlStateValueOn;
        self.follow.font = [NSFont systemFontOfSize:11];
        [self addSubview:self.follow];
        [self setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    }
    return self;
}
- (void)layout {
    [super layout];
    double w = self.bounds.size.width, h = self.bounds.size.height, side = w - 270,
           transport = h - 116;
    self.fileLabel.frame = NSMakeRect(170, 22, std::max(150., w - 800), 22);
    self.formatLabel.frame = NSMakeRect(170, 47, std::max(150., w - 800), 18);
    double x = w - 614;
    double widths[] = {158, 110, 232};
    for (int i = 0; i < 3; ++i) {
        self.saveButtons[i].frame = NSMakeRect(x, 25, widths[i], 30);
        x += widths[i] + 10;
    }
    self.notes.frame = NSMakeRect(w - 48, 25, 30, 30);
    x = 18;
    for (NSButton *b in self.toolButtons) {
        double width = b.tag == 42 ? 80 : 64;
        b.frame = NSMakeRect(x, 90, width, 30);
        x += width + 7;
    }
    self.overview.frame = NSMakeRect(12, 164, side - 24, 54);
    self.wave.frame = NSMakeRect(0, 230, side, std::max(150., transport - 270));
    for (int i = 0; i < 4; ++i)
        self.editButtons[i].frame = NSMakeRect(18 + i * 58, transport - 34, 52, 26);
    self.follow.frame = NSMakeRect(side - 230, transport - 32, 100, 24);
    self.amplitude.frame = NSMakeRect(side - 125, transport - 34, 110, 26);
    self.units.frame = NSMakeRect(side + 16, 172, 238, 28);
    for (int i = 0; i < 3; ++i) {
        self.inspectorLabels[i].frame = NSMakeRect(side + 18, 216 + i * 34, 42, 22);
        self.timeFields[i].frame = NSMakeRect(side + 64, 212 + i * 34, 188, 26);
    }
    self.editButtons[4].frame = NSMakeRect(side + 18, 322, 70, 28);
    self.editButtons[5].frame = NSMakeRect(side + 100, 322, 100, 28);
    for (int i = 6; i <= 8; ++i)
        self.editButtons[i].frame = NSMakeRect(side + 18 + (i - 6) * 80, 446, 72, 28);
    self.markers.frame = NSMakeRect(side + 18, 522, 234, 28);
    self.editButtons[9].frame = NSMakeRect(side + 18, 560, 88, 28);
    self.editButtons[10].frame = NSMakeRect(side + 111, 560, 54, 28);
    self.editButtons[11].frame = NSMakeRect(side + 170, 560, 82, 28);
    x = 20;
    for (NSButton *b in self.transportButtons) {
        b.frame = NSMakeRect(x, transport + 26, 46, 34);
        x += 55;
    }
    self.clockLabel.frame = NSMakeRect(315, transport + 20, 220, 30);
    self.playState.frame = NSMakeRect(315, transport + 53, 300, 20);
    self.meterLabel.frame = NSMakeRect(w - 390, transport + 15, 230, 22);
    self.monitor.frame = NSMakeRect(w - 135, transport + 35, 110, 24);
    self.statusLabel.frame = NSMakeRect(20, h - 25, w - 40, 20);
    [self.wave updateKnob];
}
- (void)drawRect:(NSRect)r {
    [bg() setFill];
    fill(self.bounds);
    double w = self.bounds.size.width, h = self.bounds.size.height, side = w - 270, t = h - 116;
    [panelColor() setFill];
    fill(NSMakeRect(0, 0, w, 74));
    fill(NSMakeRect(0, 76, w, 58));
    fill(NSMakeRect(side, 134, 270, t - 134));
    fill(NSMakeRect(0, t, w, 88));
    label(@"声刻", NSMakePoint(30, 18), 24, mint());
    label(@"C++ · AUDIO EDITOR", NSMakePoint(30, 48), 9, NSColor.secondaryLabelColor);
    label(@"全局总览", NSMakePoint(22, 142), 11, NSColor.secondaryLabelColor);
    label(@"滚轮随指针缩放 · 旋钮调音量 · 选区拖出 WAV", NSMakePoint(140, 142), 11,
          NSColor.secondaryLabelColor);
    label(@"时间选区", NSMakePoint(side + 18, 146), 13, NSColor.labelColor);
    label(@"音量与处理", NSMakePoint(side + 18, 374), 13, NSColor.labelColor);
    label(@"选中片段，在波形上方旋钮滚动调音量", NSMakePoint(side + 18, 404), 11,
          NSColor.secondaryLabelColor);
    label(@"点别处完成，边界自动平滑衔接", NSMakePoint(side + 18, 424), 11,
          NSColor.secondaryLabelColor);
    label(@"临时标记", NSMakePoint(side + 18, 494), 13, NSColor.labelColor);
    label(@"拖出：WAV · 48 kHz · 24-bit · 立体声", NSMakePoint(side + 18, 610), 11,
          NSColor.secondaryLabelColor);
    label(@"首尾自动加 15 ms 淡入淡出", NSMakePoint(side + 18, 630), 11,
          NSColor.secondaryLabelColor);
    label(@"监听音量", NSMakePoint(w - 130, t + 12), 11, NSColor.secondaryLabelColor);
    for (int c = 0; c < 2; ++c) {
        double y = t + 46 + c * 17;
        [color(1, 1, 1, .06) setFill];
        fill(NSMakeRect(w - 390, y, 220, 8));
        double db = 20 * log10(std::max(.000001f, self.owner->meter[c]));
        [self.owner->clipped[c] ? NSColor.systemRedColor : mint() setFill];
        fill(NSMakeRect(w - 390, y, 220 * std::clamp((db + 60) / 60, 0., 1.), 8));
    }
    line(NSMakePoint(side, 134), NSMakePoint(side, t), color(1, 1, 1, .1));
}
- (void)refresh {
    auto &a = self.owner->editor;
    self.fileLabel.stringValue =
        [NSString stringWithFormat:@"%@%@", self.owner.fileName, a.dirty() ? @"  ●" : @""];
    NSString *codec =
        self.owner->source ? ns(self.owner->source->encoding.label()) : @"WAV · 24-bit";
    self.formatLabel.stringValue =
        a.state.audio.frames() ? [NSString stringWithFormat:@"%@ · %@ · %.1f kHz",
                                                            ns(timeText(a.state.audio.seconds())),
                                                            codec, a.state.audio.rate / 1000]
                               : @"从文件打开，处理后直接保存";
    self.statusLabel.stringValue = self.owner.status ?: @"";
    BOOL enabled = [self.owner canEdit], has = a.state.audio.frames() > 0,
         selected = !a.state.selection.empty();
    for (NSButton *b in self.saveButtons)
        b.enabled = enabled && has && (b.tag == 16 || bool(self.owner->source));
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
    BOOL samples = self.units.indexOfSelectedItem == 1;
    Frame values[] = {a.state.selection.begin, a.state.selection.end, a.state.selection.size()};
    for (int i = 0; i < 3; ++i) {
        self.timeFields[i].enabled = enabled && has;
        self.timeFields[i].stringValue =
            samples ? [NSString stringWithFormat:@"%lld", (long long)values[i]]
                    : ns(timeText(values[i] / a.state.audio.rate));
    }
    NSInteger old = self.markers.indexOfSelectedItem;
    [self.markers removeAllItems];
    for (auto &m : a.state.audio.markers)
        [self.markers
            addItemWithTitle:[NSString stringWithFormat:@"%@  %@",
                                                        ns(timeText(m.frame / a.state.audio.rate)),
                                                        ns(m.name)]];
    if (!a.state.audio.markers.size())
        [self.markers addItemWithTitle:@"尚无标记"];
    else if (old >= 0 && old < self.markers.numberOfItems)
        [self.markers selectItemAtIndex:old];
    self.markers.enabled = enabled && !a.state.audio.markers.empty();
    self.editButtons[10].enabled = self.editButtons[11].enabled = self.markers.enabled;
    self.wave.needsDisplay = YES;
    self.overview.needsDisplay = YES;
    self.needsDisplay = YES;
    [self.wave updateKnob];
    [self refreshTransport];
}
- (void)refreshTransport {
    SKApp *o = self.owner;
    self.clockLabel.stringValue = ns(
        timeText(o.recording ? o.recorder.currentTime : o.playhead / o->editor.state.audio.rate));
    self.playState.stringValue = o.recording    ? @"录音中"
                                 : o.previewing ? @"效果预听 · 未应用"
                                 : o.playing    ? @"播放中 · 空格停止"
                                 : o.paused     ? @"暂停 · P / 逗号继续"
                                                : @"停止 · 空格播放 / Shift + 空格至末尾";
    self.transportButtons[1].title = (o.playing || o.paused) ? @"■" : @"▶";
    self.transportButtons[1].enabled = [o canEdit] && o->editor.state.audio.frames() > 0;
    self.transportButtons[2].enabled = (o.playing || o.paused) && [o canEdit];
    self.transportButtons[3].enabled = !o.busy && !o.panelOpen;
    self.transportButtons[3].title = o.recording ? @"■" : @"●";
    self.transportButtons[4].contentTintColor = o.loop ? mint() : NSColor.secondaryLabelColor;
    self.meterLabel.stringValue = [NSString
        stringWithFormat:@"L %5.1f    R %5.1f dBFS", 20 * log10(std::max(.000001f, o->holds[0])),
                         20 * log10(std::max(.000001f, o->holds[1]))];
    self.wave.needsDisplay = YES;
    self.needsDisplay = YES;
}
- (void)mouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (e.clickCount == 2 && p.y < 74) {
        [self.owner.window maximize:nil];
        return;
    }
    if (p.y > self.bounds.size.height - 116 && p.x > self.bounds.size.width - 400 &&
        p.x < self.bounds.size.width - 150) {
        for (int c = 0; c < 2; ++c) {
            self.owner->holds[c] = 0;
            self.owner->clipped[c] = false;
        }
    }
    [self.owner flushGain];
    [self.owner refresh];
    [self.window makeFirstResponder:self.wave];
}
@end

@implementation SKApp
- (BOOL)canEdit {
    return !self.busy && !self.recording && !self.panelOpen;
}
- (void)refresh {
    [self.root refresh];
}
- (void)error:(NSString *)message {
    self.status = @"操作未完成";
    [self refresh];
    NSAlert *a = [NSAlert new];
    a.messageText = @"操作未完成";
    a.informativeText = message;
    if (self.window.attachedSheet)
        [a runModal];
    else
        [a beginSheetModalForWindow:self.window completionHandler:nil];
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    self.fileName = @"未打开音频";
    self.status = @"打开一段音频，开始剪辑";
    self.follow = YES;
    self.volume = 1;
    editor.load(Document());
    NSArray<NSString *> *args = NSProcessInfo.processInfo.arguments;
    NSUInteger render = [args indexOfObject:@"--render-preview"];
    if (render != NSNotFound && render + 1 < args.count)
        self.renderPath = args[render + 1];
    self.window = [[SKWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, 1280, 820)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                            NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    self.window.owner = self;
    self.window.delegate = self;
    self.window.title = @"声刻 C++";
    self.window.titlebarAppearsTransparent = YES;
    self.window.backgroundColor = panelColor();
    self.window.minSize = NSMakeSize(1120, 790);
    self.window.releasedWhenClosed = NO;
    self.root = [[SKRoot alloc] initWithOwner:self];
    self.window.contentView = self.root;
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    self.engine = [AVAudioEngine new];
    self.player = [AVAudioPlayerNode new];
    [self.engine attachNode:self.player];
    [self buildMenu];
    try {
        std::filesystem::path path;
        if (self.renderPath)
            path = std::filesystem::path(str(self.renderPath)).parent_path() / "preview-notes.md";
        else
            path = std::filesystem::path(str(NSHomeDirectory())) /
                   "Library/Application Support/WaveStudio/使用建议.md";
        notesStore = std::make_unique<Notes>(path, "0.6.0-cpp");
    } catch (const std::exception &e) {
        self.status = ns(e.what());
    }
    __weak SKApp *weak = self;
    self.timer = [NSTimer scheduledTimerWithTimeInterval:.035
                                                 repeats:YES
                                                   block:^(NSTimer *t) {
                                                       [weak tick];
                                                   }];
    self.keyMonitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                     handler:^NSEvent *(NSEvent *e) {
                                         SKApp *s = weak;
                                         if (!s || e.window != s.window || s.window.attachedSheet ||
                                             [s.window.firstResponder
                                                 isKindOfClass:NSTextView.class] ||
                                             s.busy || s.panelOpen)
                                             return e;
                                         if (e.modifierFlags & NSEventModifierFlagCommand)
                                             return e;
                                         return [s handleKey:e] ? nil : e;
                                     }];
    self.clickMonitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown
                                     handler:^NSEvent *(NSEvent *e) {
                                         SKApp *s = weak;
                                         if (s && s->editor.pendingDB && e.window == s.window) {
                                             NSPoint p =
                                                 [s.root.wave.knob convertPoint:e.locationInWindow
                                                                       fromView:nil];
                                             if (!NSPointInRect(p, s.root.wave.knob.bounds))
                                                 [s flushGain];
                                         }
                                         return e;
                                     }];
    [self refresh];
    [self.window makeFirstResponder:self.root.wave];
    [NSApp activateIgnoringOtherApps:YES];
    if ([args containsObject:@"--demo"] || self.renderPath) {
        editor.load(demo());
        self.fileName = @"晨间片段 · 合成示例";
        self.status = @"合成示例 · 可直接试听和剪辑";
        editor.select({96000, 264000});
        self.playhead = 96000;
        [self refresh];
    }
    if (self.pendingURL) {
        [self loadURL:self.pendingURL];
        self.pendingURL = nil;
    }
    NSUInteger open = [args indexOfObject:@"--open"];
    if (open != NSNotFound && open + 1 < args.count)
        [self loadURL:[NSURL fileURLWithPath:args[open + 1]]];
#ifdef SK_UI_CHECKS
    [NSTimer scheduledTimerWithTimeInterval:1
                                    repeats:NO
                                      block:^(NSTimer *t) {
                                          [self runUIChecks];
                                      }];
    return;
#endif
    if (self.renderPath)
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            [self.root layoutSubtreeIfNeeded];
            [self.root displayIfNeeded];
            NSBitmapImageRep *image =
                [self.root bitmapImageRepForCachingDisplayInRect:self.root.bounds];
            [self.root cacheDisplayInRect:self.root.bounds toBitmapImageRep:image];
            [[image representationUsingType:NSBitmapImageFileTypePNG
                                 properties:@{}] writeToFile:self.renderPath atomically:YES];
            self.allowQuit = YES;
            [NSApp terminate:nil];
        });
}
- (void)perform:(NSString *)text task:(std::function<void()>)task completion:(void (^)(void))done {
    self.busy = YES;
    self.status = text;
    [self refresh];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            try {
                task();
                dispatch_async(dispatch_get_main_queue(), ^{
                    self.busy = NO;
                    done();
                    [self refresh];
                });
            } catch (const std::exception &e) {
                NSString *message = ns(e.what());
                dispatch_async(dispatch_get_main_queue(), ^{
                    self.busy = NO;
                    self.afterSave = nil;
                    [self error:message];
                });
            }
        }
    });
}
- (void)editWith:(std::function<void(Editor &)>)action {
    if (![self canEdit])
        return;
    [self stop];
    auto next = std::make_shared<Editor>(editor);
    [self perform:@"正在处理音频…"
        task:[next, action] { action(*next); }
        completion:^{
            self->editor = std::move(*next);
            self.playhead = self->editor.state.selection.begin;
            self.keyboardSelection = NO;
            self.status = @"处理完成 · ⌘Z 可撤销";
            [self.window makeFirstResponder:self.root.wave];
        }];
}
- (void)flushGain {
    if (!editor.pendingDB || self.busy)
        return;
    try {
        editor.flushGain();
        self.status = @"选区音量已应用 · 边界平滑衔接";
        [self refresh];
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
    }
}
- (void)select:(Range)r {
    if (![self canEdit])
        return;
    [self stop];
    try {
        editor.select(r);
        self.playhead = r.begin;
        self.keyboardSelection = NO;
        [self refresh];
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
    }
}
- (BOOL)confirmDiscard:(void (^)(void))next {
    [self flushGain];
    if (!editor.dirty()) {
        next();
        return YES;
    }
    NSAlert *a = [NSAlert new];
    a.messageText = @"当前音频有未保存的修改";
    a.informativeText = source ? @"先写入原文件，再继续；也可以放弃本次修改。"
                               : @"先保存为副本，再继续；也可以放弃本次修改。";
    [a addButtonWithTitle:source ? @"写入并覆盖原文件" : @"保存为副本"];
    [a addButtonWithTitle:@"取消"];
    [a addButtonWithTitle:@"放弃修改"];
    auto result = [a runModal];
    if (result == NSAlertFirstButtonReturn) {
        self.afterSave = next;
        if (source)
            [self overwrite];
        else
            [self saveCopy];
    } else if (result == NSAlertThirdButtonReturn) {
        next();
        return YES;
    }
    return NO;
}
- (void)openURL:(NSURL *)url {
    if (![self canEdit])
        return;
    [self confirmDiscard:^{
        [self loadURL:url];
    }];
}
- (void)loadURL:(NSURL *)url {
    [self stop];
    auto d = std::make_shared<Document>();
    auto src = std::make_shared<std::optional<Source>>();
    auto path = std::filesystem::path(str(url.path));
    [self perform:@"正在读取音频…"
        task:[d, src, path] {
            src->emplace(path);
            *d = readAudio((*src)->path);
            (*src)->assertUnchanged();
        }
        completion:^{
            self->editor.load(*d);
            self->source = *src;
            self.fileName = url.lastPathComponent;
            self.playhead = 0;
            self.status = @"已打开 · 拖选波形开始编辑";
            [[NSDocumentController sharedDocumentController] noteNewRecentDocumentURL:url];
            [self.window makeFirstResponder:self.root.wave];
        }];
}
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls {
    if (!urls.count)
        return;
    if (!self.window)
        self.pendingURL = urls.firstObject;
    else
        [self openURL:urls.firstObject];
}
- (void)acceptDrop:(NSURL *)url {
    if (![self canEdit])
        return;
    NSString *ext = url.pathExtension.lowercaseString;
    if ([ext isEqualToString:@"md"] || [ext isEqualToString:@"markdown"]) {
        try {
            if (!notesStore)
                throw std::runtime_error("使用建议存储不可用。");
            if (self.notesText && ![self saveNotes])
                return;
            notesStore->importFile(str(url.path));
            [self showNotes];
            self.notesText.string = ns(notesStore->body);
        } catch (const std::exception &e) {
            [self error:ns(e.what())];
        }
    } else
        [self openURL:url];
}
- (void)completeSave:(uint64_t)revision message:(NSString *)message {
    editor.saved = revision;
    self.status = message;
    void (^next)(void) = self.afterSave;
    self.afterSave = nil;
    [self refresh];
    if (next)
        next();
    else
        [self.window makeFirstResponder:self.root.wave];
}
- (void)overwrite {
    if (![self canEdit] || !source || !editor.state.audio.frames())
        return;
    [self flushGain];
    [self stop];
    auto d = editor.state.audio;
    auto src = *source;
    auto next = std::make_shared<std::optional<Source>>();
    [self perform:@"正在写入原文件…"
        task:[d, src, next] {
            writeAudio(d, src.path, src.encoding, &src);
            next->emplace(src.path);
        }
        completion:^{
            self->source = *next;
            [self completeSave:d.revision message:@"已写入并覆盖原文件"];
        }];
}
- (void)formatChanged:(NSPopUpButton *)sender {
    if (!self.savePanel)
        return;
    auto &e = formats.at(sender.indexOfSelectedItem);
    NSString *name = self.savePanel.nameFieldStringValue;
    if ([name.pathExtension.lowercaseString isEqualToString:self.previousExtension])
        name = name.stringByDeletingPathExtension;
    NSString *ext = ns(e.extension());
    self.savePanel.allowedContentTypes = @[ [UTType typeWithFilenameExtension:ext] ?: UTTypeAudio ];
    self.savePanel.nameFieldStringValue = [name stringByAppendingPathExtension:ext];
    self.previousExtension = ext;
}
- (void)saveCopy {
    if (![self canEdit] || !editor.state.audio.frames())
        return;
    [self flushGain];
    [self stop];
    try {
        formats = copyFormats(editor.state.audio);
        if (source)
            formats.insert(formats.begin(), source->encoding);
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
        return;
    }
    self.savePanel = [NSSavePanel savePanel];
    self.savePanel.title = @"保存为副本";
    self.savePanel.canCreateDirectories = YES;
    self.savePanel.allowsOtherFileTypes = NO;
    self.savePanel.extensionHidden = NO;
    self.previousExtension = ns(source ? source->encoding.extension() : "wav");
    self.savePanel.nameFieldStringValue = [[self.fileName.stringByDeletingPathExtension
        stringByAppendingString:@"-副本"] stringByAppendingPathExtension:self.previousExtension];
    if (source)
        self.savePanel.directoryURL =
            [NSURL fileURLWithPath:ns(source->path.parent_path().string())];
    NSView *accessory = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 450, 70)];
    NSTextField *l = field(@"格式：", 12);
    l.frame = NSMakeRect(8, 40, 48, 22);
    [accessory addSubview:l];
    self.formatPicker = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(60, 36, 380, 28)
                                                   pullsDown:NO];
    for (size_t i = 0; i < formats.size(); ++i)
        [self.formatPicker
            addItemWithTitle:(source && i == 0)
                                 ? [@"与源文件相同 · "
                                       stringByAppendingString:ns(formats[i].label())]
                                 : ns(formats[i].label())];
    if (!source)
        [self.formatPicker selectItemAtIndex:1];
    self.formatPicker.target = self;
    self.formatPicker.action = @selector(formatChanged:);
    [accessory addSubview:self.formatPicker];
    NSTextField *hint = field(@"保存完整音频，保持采样率与声道；源文件不变。", 11);
    hint.textColor = NSColor.secondaryLabelColor;
    hint.frame = NSMakeRect(60, 6, 380, 24);
    [accessory addSubview:hint];
    self.savePanel.accessoryView = accessory;
    [self formatChanged:self.formatPicker];
    self.panelOpen = YES;
    [self refresh];
    [self.savePanel
        beginSheetModalForWindow:self.window
               completionHandler:^(NSModalResponse result) {
                   self.panelOpen = NO;
                   NSURL *url = self.savePanel.URL;
                   auto encoding = self->formats.at(self.formatPicker.indexOfSelectedItem);
                   self.savePanel = nil;
                   self.formatPicker = nil;
                   if (result != NSModalResponseOK || !url) {
                       self.afterSave = nil;
                       [self refresh];
                       return;
                   }
                   auto d = self->editor.state.audio;
                   auto src = self->source;
                   auto path = std::filesystem::path(str(url.path));
                   [self perform:@"正在保存副本…"
                       task:[d, src, path, encoding] {
                           if (src && std::filesystem::weakly_canonical(path) == src->path)
                               throw std::runtime_error("副本不能使用源文件的路径，请另取文件名。");
                           writeAudio(d, path, encoding);
                       }
                       completion:^{
                           [self completeSave:d.revision
                                      message:[@"已保存副本 · "
                                                  stringByAppendingString:url.lastPathComponent]];
                       }];
               }];
}
- (void)convertWAV {
    if (![self canEdit] || !source)
        return;
    [self flushGain];
    [self stop];
    auto d = editor.state.audio;
    auto src = *source;
    auto output = std::make_shared<std::filesystem::path>();
    [self perform:@"正在保存 WAV 并校验…"
        task:[d, src, output] {
            src.assertUnchanged();
            auto base = src.path;
            auto dest = base;
            dest.replace_extension("wav");
            int n = 1;
            while (std::filesystem::exists(dest)) {
                dest = base.parent_path() /
                       (base.stem().string() + "-转换" +
                        (n == 1 ? std::string() : "-" + std::to_string(n)) + ".wav");
                ++n;
            }
            writeAudio(d, dest, Encoding::pcm(d.rate, d.channels), nullptr, true);
            *output = dest;
        }
        completion:^{
            try {
                src.assertUnchanged();
                NSURL *url = [NSURL fileURLWithPath:ns(src.path.string())];
                NSError *error = nil;
                if (![[NSFileManager defaultManager] trashItemAtURL:url
                                                   resultingItemURL:nil
                                                              error:&error])
                    throw std::runtime_error(str(error.localizedDescription));
                self->source.emplace(*output);
                self.fileName = ns(output->filename().string());
                [self completeSave:d.revision message:@"WAV 已保存 · 源文件已移入废纸篓"];
            } catch (const std::exception &e) {
                self.afterSave = nil;
                [self error:[NSString stringWithFormat:@"WAV 已保存到 %@；源文件未删除：%@",
                                                       ns(output->string()), ns(e.what())]];
            }
        }];
}
- (void)stop {
    ++generation;
    [self.player stop];
    [self.engine stop];
    self.playing = NO;
    self.paused = NO;
    self.previewing = NO;
    outstanding = 0;
    self.playhead = editor.state.selection.begin;
    meter[0] = meter[1] = 0;
}
- (void)playFrom:(Frame)start range:(Range)range document:(Document)document preview:(BOOL)preview {
    if (![self canEdit] || range.empty() || start >= range.end)
        return;
    [self stop];
    playback = std::move(document);
    playRange = range;
    scheduled = std::max(range.begin, start);
    origin = scheduled;
    self.playhead = scheduled;
    self.previewing = preview;
    AVAudioFormat *format =
        [[AVAudioFormat alloc] initStandardFormatWithSampleRate:playback.rate
                                                       channels:playback.channels];
    [self.engine disconnectNodeOutput:self.player];
    [self.engine connect:self.player to:self.engine.mainMixerNode format:format];
    NSError *error = nil;
    if (![self.engine startAndReturnError:&error]) {
        [self error:error.localizedDescription];
        return;
    }
    self.player.volume = self.muted ? 0 : self.volume;
    self.playing = YES;
    [self fillPlayback];
    [self.player play];
    [self.root refreshTransport];
}
- (void)fillPlayback {
    while (outstanding < 3) {
        if (scheduled >= playRange.end) {
            if (self.loop)
                scheduled = playRange.begin;
            else
                break;
        }
        BOOL shortLoop = self.loop && playRange.size() < 2048;
        Frame count = shortLoop ? 2048 : std::min<Frame>(2048, playRange.end - scheduled);
        AVAudioFormat *format =
            [[AVAudioFormat alloc] initStandardFormatWithSampleRate:playback.rate
                                                           channels:playback.channels];
        AVAudioPCMBuffer *buffer = [[AVAudioPCMBuffer alloc]
            initWithPCMFormat:format
                frameCapacity:AVAudioFrameCount(std::max<Frame>(count, 256))];
        buffer.frameLength = AVAudioFrameCount(std::max<Frame>(count, 256));
        for (int c = 0; c < playback.channels; ++c)
            std::fill(buffer.floatChannelData[c], buffer.floatChannelData[c] + buffer.frameLength,
                      0.f);
        auto values = playback.samples(shortLoop ? playRange : Range{scheduled, scheduled + count});
        for (Frame i = 0; i < count; ++i) {
            Frame f = shortLoop
                          ? playRange.begin + (scheduled - playRange.begin + i) % playRange.size()
                          : scheduled + i;
            size_t at = shortLoop ? size_t(f - playRange.begin) : size_t(i);
            float g =
                !self.previewing && playback.revision == editor.state.audio.revision
                    ? gainMultiplier(f, editor.state.selection, editor.pendingDB, playback.rate)
                    : 1;
            for (int c = 0; c < playback.channels; ++c)
                buffer.floatChannelData[c][i] = values[at * playback.channels + c] * g;
        }
        scheduled = shortLoop
                        ? playRange.begin + (scheduled - playRange.begin + count) % playRange.size()
                        : scheduled + count;
        ++outstanding;
        uint64_t token = generation;
        __weak SKApp *weak = self;
        [self.player scheduleBuffer:buffer
             completionCallbackType:AVAudioPlayerNodeCompletionDataPlayedBack
                  completionHandler:^(AVAudioPlayerNodeCompletionCallbackType type) {
                      dispatch_async(dispatch_get_main_queue(), ^{
                          SKApp *s = weak;
                          if (!s || s->generation != token)
                              return;
                          --s->outstanding;
                          [s fillPlayback];
                          if (!s->outstanding) {
                              [s stop];
                              s.status = @"播放结束";
                              [s refresh];
                          }
                      });
                  }];
    }
}
- (void)tick {
    if (self.playing) {
        AVAudioTime *node = self.player.lastRenderTime;
        AVAudioTime *time = node ? [self.player playerTimeForNodeTime:node] : nil;
        if (time && time.sampleTime >= 0) {
            Frame elapsed = time.sampleTime;
            if (!self.loop && elapsed >= playRange.end - origin) {
                [self stop];
                self.status = @"播放结束";
                [self refresh];
                return;
            }
            self.playhead = self.loop ? playRange.begin +
                                            (origin - playRange.begin + elapsed) % playRange.size()
                                      : std::min(playRange.end, origin + elapsed);
            if (self.follow && !self.previewing &&
                (self.playhead < editor.viewStart ||
                 self.playhead > editor.viewStart + editor.viewLength * .92)) {
                editor.viewStart = self.playhead - editor.viewLength * .15;
                editor.clampView();
                self.root.overview.needsDisplay = YES;
            }
            Frame a = std::max<Frame>(playRange.begin, self.playhead - 256),
                  b = std::min(playRange.end, self.playhead + 256);
            for (int c = 0; c < 2; ++c) {
                float value = 0;
                if (c < playback.channels && a < b) {
                    auto p = playback.peak({a, b}, c);
                    value = std::max(abs(p.low), abs(p.high)) *
                            gainMultiplier(self.playhead, editor.state.selection,
                                           self.previewing ? 0 : editor.pendingDB, playback.rate);
                }
                meter[c] = std::max(value, meter[c] * .72f);
                holds[c] = std::max(holds[c], value);
                clipped[c] |= value >= 1;
            }
        }
    } else if (self.recording) {
        [self.recorder updateMeters];
        for (int c = 0; c < 2; ++c) {
            meter[c] =
                pow(10, [self.recorder
                            peakPowerForChannel:std::min(c, editor.state.audio.channels - 1)] /
                            20);
            holds[c] = std::max(holds[c], meter[c]);
            clipped[c] |= meter[c] >= 1;
        }
    }
    [self.root refreshTransport];
}
- (void)record {
    if (self.recording) {
        [self.recorder stop];
        self.recording = NO;
        self.recorder = nil;
        NSURL *url = self.recordingURL;
        self.recordingURL = nil;
        auto next = std::make_shared<Editor>(editor);
        [self perform:@"正在整理录音…"
            task:[next, url] {
                auto recorded = readAudio(str(url.path));
                if (recorded.rate != next->state.audio.rate ||
                    recorded.channels != next->state.audio.channels)
                    throw std::runtime_error("录音采样率或声道不匹配，原始录音保留在 " +
                                             str(url.path));
                auto r = next->state.selection;
                next->commit(next->state.audio.replace(r, recorded.pieces),
                             {r.begin, r.begin + recorded.frames()}, "录音");
            }
            completion:^{
                self->editor = std::move(*next);
                [[NSFileManager defaultManager] removeItemAtURL:url error:nil];
                self.playhead = self->editor.state.selection.begin;
                self.status = @"录音完成 · 可撤销";
            }];
        return;
    }
    if (![self canEdit])
        return;
    [self flushGain];
    [self stop];
    self.recordingURL =
        [NSURL fileURLWithPath:[NSTemporaryDirectory()
                                   stringByAppendingPathComponent:
                                       [NSString stringWithFormat:@"Shengke-recording-%@.wav",
                                                                  NSUUID.UUID.UUIDString]]];
    NSDictionary *settings = @{
        AVFormatIDKey : @(kAudioFormatLinearPCM),
        AVSampleRateKey : @(editor.state.audio.rate),
        AVNumberOfChannelsKey : @(editor.state.audio.channels),
        AVLinearPCMBitDepthKey : @32,
        AVLinearPCMIsFloatKey : @YES,
        AVLinearPCMIsBigEndianKey : @NO
    };
    NSError *error = nil;
    self.recorder = [[AVAudioRecorder alloc] initWithURL:self.recordingURL
                                                settings:settings
                                                   error:&error];
    self.recorder.meteringEnabled = YES;
    if (!self.recorder || ![self.recorder record]) {
        [self error:error.localizedDescription ?: @"无法录音，请检查麦克风权限和输入设备。"];
        return;
    }
    self.recording = YES;
    self.status = @"录音中 · 点击录音按钮结束";
    [self refresh];
}
- (void)selectionChanged:(NSTextField *)field {
    if (![self canEdit])
        return;
    try {
        BOOL samples = self.root.units.indexOfSelectedItem == 1;
        Frame start = parseTime(str(self.root.timeFields[0].stringValue), editor.state.audio.rate,
                                samples),
              end = field.tag == 2 ? start + parseTime(str(self.root.timeFields[2].stringValue),
                                                       editor.state.audio.rate, samples)
                                   : parseTime(str(self.root.timeFields[1].stringValue),
                                               editor.state.audio.rate, samples);
        [self select:{start, end}];
        [self.window makeFirstResponder:self.root.wave];
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
    }
}
- (void)unitsChanged:(id)sender {
    [self refresh];
}
- (void)amplitudeChanged:(NSPopUpButton *)sender {
    editor.scale = pow(2, sender.indexOfSelectedItem);
    [self refresh];
}
- (void)volumeChanged:(NSSlider *)sender {
    self.volume = sender.floatValue;
    self.player.volume = self.muted ? 0 : self.volume;
}
- (void)followChanged:(NSButton *)sender {
    self.follow = sender.state == NSControlStateValueOn;
}
- (void)markerChosen:(NSPopUpButton *)sender {
    NSInteger i = sender.indexOfSelectedItem;
    if (i < 0 || i >= NSInteger(editor.state.audio.markers.size()))
        return;
    Frame f = editor.state.audio.markers[i].frame;
    [self select:{f, f}];
    editor.viewStart = f - editor.viewLength / 2;
    editor.clampView();
    [self refresh];
}
- (void)showWorkflow {
    if (!self.workflow) {
        self.workflow = [[NSPanel alloc]
            initWithContentRect:NSMakeRect(0, 0, 480, 300)
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                NSWindowStyleMaskUtilityWindow
                        backing:NSBackingStoreBuffered
                          defer:NO];
        self.workflow.title = @"工作流";
        self.workflow.releasedWhenClosed = NO;
        NSView *v = self.workflow.contentView;
        NSTextField *title = field(@"暂无工作流", 18);
        title.alignment = NSTextAlignmentCenter;
        title.frame = NSMakeRect(30, 155, 420, 30);
        [v addSubview:title];
        NSTextField *detail = field(@"添加后，可在这里管理，也可从工作流菜单一键运行。", 12);
        detail.textColor = NSColor.secondaryLabelColor;
        detail.alignment = NSTextAlignmentCenter;
        detail.frame = NSMakeRect(20, 120, 440, 25);
        [v addSubview:detail];
        [self.workflow center];
    }
    [self.workflow makeKeyAndOrderFront:nil];
}
- (void)showNotes {
    if (!notesStore) {
        [self error:@"使用建议存储不可用。"];
        return;
    }
    if (!self.notesPanel) {
        self.notesPanel = [[NSPanel alloc]
            initWithContentRect:NSMakeRect(0, 0, 610, 450)
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                NSWindowStyleMaskResizable
                        backing:NSBackingStoreBuffered
                          defer:NO];
        self.notesPanel.title = @"使用建议 · 0.6.0 C++";
        self.notesPanel.releasedWhenClosed = NO;
        self.notesPanel.delegate = self;
        self.notesPanel.minSize = NSMakeSize(500, 350);
        NSView *v = self.notesPanel.contentView;
        NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 50, 578, 350)];
        scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        scroll.hasVerticalScroller = YES;
        scroll.borderType = NSBezelBorder;
        self.notesText = [[SKNotesView alloc] initWithFrame:NSMakeRect(0, 0, 578, 350)];
        ((SKNotesView *)self.notesText).owner = self;
        [self.notesText registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
        self.notesText.richText = NO;
        self.notesText.editable = YES;
        self.notesText.selectable = YES;
        self.notesText.allowsUndo = YES;
        self.notesText.font = [NSFont systemFontOfSize:14];
        self.notesText.textContainerInset = NSMakeSize(12, 12);
        self.notesText.verticallyResizable = YES;
        self.notesText.horizontallyResizable = NO;
        self.notesText.autoresizingMask = NSViewWidthSizable;
        self.notesText.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
        self.notesText.textContainer.widthTracksTextView = YES;
        self.notesText.delegate = self;
        scroll.documentView = self.notesText;
        [v addSubview:scroll];
        NSTextField *hint = field(@"随时记录，关闭即保存；升级保留全文。拖入 .md 可追加。", 12);
        hint.frame = NSMakeRect(16, 414, 578, 22);
        hint.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
        [v addSubview:hint];
        self.notesStatus = field(@"已保存", 11);
        self.notesStatus.frame = NSMakeRect(16, 15, 470, 24);
        self.notesStatus.autoresizingMask = NSViewWidthSizable;
        [v addSubview:self.notesStatus];
        NSButton *close = button(self, @"关闭", 71);
        close.frame = NSMakeRect(516, 12, 78, 28);
        close.autoresizingMask = NSViewMinXMargin;
        [v addSubview:close];
        [self.notesPanel center];
    }
    self.notesText.string = ns(notesStore->body);
    [self.notesPanel makeKeyAndOrderFront:nil];
    [self.notesPanel makeFirstResponder:self.notesText];
}
- (BOOL)saveNotes {
    if (!notesStore || !self.notesText)
        return YES;
    try {
        notesStore->save(str(self.notesText.string));
        self.notesStatus.stringValue = @"已保存 · 升级保留全文";
        return YES;
    } catch (const std::exception &e) {
        self.notesStatus.stringValue = ns(e.what());
        return NO;
    }
}
- (void)textDidChange:(NSNotification *)note {
    [self saveNotes];
}
- (void)command:(id)sender {
    NSInteger tag = [sender isKindOfClass:NSNumber.class] ? [sender integerValue] : [sender tag];
    if (tag == 61) {
        [self showWorkflow];
        return;
    }
    if (tag == 70) {
        [self showNotes];
        return;
    }
    if (tag == 71) {
        if ([self saveNotes])
            [self.notesPanel close];
        return;
    }
    if (tag == 1) {
        [NSApp orderFrontStandardAboutPanelWithOptions:@{
            NSAboutPanelOptionApplicationName : @"声刻 C++",
            NSAboutPanelOptionApplicationVersion : @"0.6.0 开发预览"
        }];
        return;
    }
    if (tag == 55) {
        [self.window maximize:nil];
        return;
    }
    if (tag == 32) {
        [self record];
        return;
    }
    if (![self canEdit])
        return;
    try {
        switch (tag) {
        case 12: {
            [self confirmDiscard:^{
                NSOpenPanel *p = [NSOpenPanel openPanel];
                p.allowedContentTypes = @[ UTTypeAudio ];
                p.allowsMultipleSelection = NO;
                self.panelOpen = YES;
                [p beginSheetModalForWindow:self.window
                          completionHandler:^(NSModalResponse r) {
                              self.panelOpen = NO;
                              if (r == NSModalResponseOK)
                                  [self loadURL:p.URL];
                              else
                                  [self refresh];
                          }];
            }];
            return;
        }
        case 90:
            [self openURL:[sender representedObject]];
            return;
        case 15:
            [self overwrite];
            return;
        case 16:
            [self saveCopy];
            return;
        case 14:
            [self convertWAV];
            return;
        case 20:
            [self stop];
            editor.undo();
            self.playhead = editor.state.selection.begin;
            break;
        case 21:
            [self stop];
            editor.redo();
            self.playhead = editor.state.selection.begin;
            break;
        case 22:
            [self editWith:[](Editor &e) { e.cut(); }];
            return;
        case 23:
            editor.copy();
            self.status = @"已复制选区";
            break;
        case 24:
            [self editWith:[](Editor &e) { e.paste(); }];
            return;
        case 25:
            [self select:{0, editor.state.audio.frames()}];
            return;
        case 26:
            [self editWith:[](Editor &e) { e.remove(); }];
            return;
        case 27:
            [self editWith:[](Editor &e) { e.crop(); }];
            return;
        case 75:
            [self select:{editor.state.selection.begin, editor.state.selection.begin}];
            return;
        case 30:
            if (self.playing || self.paused)
                [self stop];
            else {
                auto range = editor.state.selection.empty()
                                 ? Range{editor.state.selection.begin, editor.state.audio.frames()}
                                 : editor.state.selection;
                if (range.empty())
                    range = {0, editor.state.audio.frames()};
                [self playFrom:range.begin range:range document:editor.state.audio preview:NO];
            }
            break;
        case 31:
            [self stop];
            break;
        case 35:
            if (self.playing) {
                [self.player pause];
                self.playing = NO;
                self.paused = YES;
            } else if (self.paused) {
                [self.player play];
                self.playing = YES;
                self.paused = NO;
            }
            break;
        case 36: {
            Frame p = self.playhead;
            [self stop];
            [self select:{p, p}];
            break;
        }
        case 37:
            [self select:{0, 0}];
            break;
        case 33: {
            BOOL active = self.playing || self.paused, wasPaused = self.paused,
                 preview = self.previewing;
            Frame p = self.playhead;
            Document doc = playback;
            Range range = playRange;
            self.loop = !self.loop;
            if (active) {
                [self playFrom:p range:range document:doc preview:preview];
                if (wasPaused) {
                    [self.player pause];
                    self.playing = NO;
                    self.paused = YES;
                }
            }
            break;
        }
        case 34: {
            auto d = editor.state.audio;
            if (!d.frames())
                break;
            d.markers.push_back(
                {self.playing || self.paused ? self.playhead : editor.state.selection.begin,
                 "标记 " + std::to_string(d.markers.size() + 1)});
            std::stable_sort(d.markers.begin(), d.markers.end(),
                             [](auto &a, auto &b) { return a.frame < b.frame; });
            editor.commit(d, editor.state.selection, "添加标记");
            break;
        }
        case 76:
        case 77: {
            auto d = editor.state.audio;
            NSInteger i = self.root.markers.indexOfSelectedItem;
            if (i < 0 || i >= NSInteger(d.markers.size()))
                break;
            if (tag == 77)
                d.markers.erase(d.markers.begin() + i);
            else {
                NSAlert *a = [NSAlert new];
                a.messageText = @"标记改名";
                NSTextField *f = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 260, 28)];
                f.stringValue = ns(d.markers[i].name);
                a.accessoryView = f;
                [a addButtonWithTitle:@"保存"];
                [a addButtonWithTitle:@"取消"];
                if ([a runModal] != NSAlertFirstButtonReturn)
                    break;
                d.markers[i].name = str(f.stringValue);
            }
            editor.commit(d, editor.state.selection, "修改标记");
            break;
        }
        case 40:
        case 41:
            if (editor.state.selection.empty())
                break;
            [self editWith:[tag](Editor &e) {
                e.apply(tag == 40 ? Effect::FadeIn : Effect::FadeOut);
            }];
            return;
        case 43:
        case 44:
        case 45:
            [self editWith:[tag](Editor &e) {
                e.apply(tag == 43 ? Effect::Silence : tag == 44 ? Effect::Reverse : Effect::Invert);
            }];
            return;
        case 42: {
            if (!editor.state.audio.frames())
                break;
            NSAlert *a = [NSAlert new];
            a.messageText = @"峰值归一化";
            a.informativeText = @"目标峰值（dBFS，−96 至 0）";
            NSTextField *f = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 220, 28)];
            f.stringValue = @"-1.0";
            a.accessoryView = f;
            [a addButtonWithTitle:@"应用"];
            [a addButtonWithTitle:@"预听 5 秒"];
            [a addButtonWithTitle:@"取消"];
            auto response = [a runModal];
            if (response == NSAlertThirdButtonReturn)
                return;
            size_t parsed = 0;
            std::string text = str(f.stringValue);
            double db = std::stod(text, &parsed);
            if (parsed != text.size() || !std::isfinite(db) || db < -96 || db > 0)
                throw std::runtime_error("归一化目标请输入 -96 至 0 dBFS。");
            if (response == NSAlertFirstButtonReturn)
                [self editWith:[db](Editor &e) { e.apply(Effect::Normalize, db); }];
            else if (response == NSAlertSecondButtonReturn) {
                [self flushGain];
                auto range = editor.effective();
                float peak = 0;
                for (int c = 0; c < editor.state.audio.channels; ++c) {
                    auto p = editor.state.audio.peak(range, c);
                    peak = std::max({peak, abs(p.low), abs(p.high)});
                }
                double gain = peak ? db - 20 * log10(peak) : 0;
                range.end = std::min(range.end, range.begin + Frame(editor.state.audio.rate * 5));
                auto preview = std::make_shared<Document>();
                auto d = editor.state.audio;
                [self perform:@"正在准备效果预听…"
                    task:[preview, d, range, gain] {
                        *preview = effect(d, range, Effect::Gain, std::clamp(gain, -96., 48.));
                    }
                    completion:^{
                        [self playFrom:range.begin range:range document:*preview preview:YES];
                    }];
            }
            return;
        }
        case 28: {
            NSAlert *a = [NSAlert new];
            a.messageText = @"插入静音（秒）";
            NSTextField *f = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 220, 28)];
            f.stringValue = @"1.0";
            a.accessoryView = f;
            [a addButtonWithTitle:@"插入"];
            [a addButtonWithTitle:@"取消"];
            if ([a runModal] == NSAlertFirstButtonReturn) {
                double seconds = std::stod(str(f.stringValue));
                [self editWith:[seconds](Editor &e) { e.addSilence(seconds); }];
            }
            return;
        }
        case 50:
            editor.zoom(2, editor.state.selection.begin);
            break;
        case 51:
            editor.zoom(.5, editor.state.selection.begin);
            break;
        case 52:
            editor.fit();
            break;
        case 53:
            if (!editor.state.selection.empty()) {
                editor.viewStart = editor.state.selection.begin;
                editor.viewLength = editor.state.selection.size();
                editor.clampView();
            }
            break;
        case 60: {
            NSAlert *a = [NSAlert new];
            a.messageText = @"声刻 C++ 快捷操作";
            a.informativeText =
                @"空格播放/停止；P "
                @"或逗号暂停；Shift＋空格从光标播放到末尾。\n滚轮围绕指针缩放，Shift＋滚轮平移。\n"
                @"选区上方旋钮调音量，点击别处提交。\n选区拖出 WAV 48k/24-bit/立体声，首尾 15 ms "
                @"淡化。\nDelete 删除自动衔接，删开头自动淡入。\n⌘S 覆盖；⇧⌘S 可选格式副本。\nM "
                @"添加标记；D/G 淡入淡出；R/T 缩放；Q/W "
                @"显示选区两端。\n工作流菜单已预留入口。右上角 ! 记录使用建议。";
            [a runModal];
            break;
        }
        default:
            break;
        }
        [self refresh];
        [self.window makeFirstResponder:self.root.wave];
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
    }
}
- (BOOL)handleKey:(NSEvent *)e {
    if (e.keyCode == 49) {
        if (!e.isARepeat) {
            if (self.recording) {
                [self record];
                return YES;
            }
            if (e.modifierFlags & NSEventModifierFlagShift) {
                if (self.playing || self.paused)
                    [self stop];
                else {
                    Frame start = editor.state.selection.begin >= editor.state.audio.frames()
                                      ? 0
                                      : editor.state.selection.begin;
                    [self playFrom:start
                             range:{start, editor.state.audio.frames()}
                          document:editor.state.audio
                           preview:NO];
                }
            } else
                [self command:@30];
        }
        return YES;
    }
    if (e.keyCode == 51 || e.keyCode == 117) {
        if (!e.isARepeat)
            [self command:@26];
        return YES;
    }
    if (e.keyCode == 53) {
        [self command:@31];
        return YES;
    }
    if (e.keyCode == 36) {
        [self command:@37];
        return YES;
    }
    if (e.keyCode == 123 || e.keyCode == 124) {
        if (![self canEdit])
            return YES;
        int dir = e.keyCode == 123 ? -1 : 1;
        if (e.modifierFlags & NSEventModifierFlagOption) {
            Frame f = dir < 0 ? 0 : editor.state.audio.frames();
            for (auto &m : editor.state.audio.markers)
                if (dir < 0 && m.frame < editor.state.selection.begin)
                    f = std::max(f, m.frame);
                else if (dir > 0 && m.frame > editor.state.selection.end)
                    f = std::min(f, m.frame);
            [self select:{f, f}];
        } else {
            [self stop];
            Frame step =
                std::max<Frame>(1, llround(editor.viewLength / [self.root.wave plotWidth]));
            if (e.modifierFlags & NSEventModifierFlagShift) {
                if (!self.keyboardSelection) {
                    self.keyboardAnchor =
                        dir < 0 ? editor.state.selection.end : editor.state.selection.begin;
                    self.keyboardHead =
                        dir < 0 ? editor.state.selection.begin : editor.state.selection.end;
                    self.keyboardSelection = YES;
                }
                self.keyboardHead = std::clamp<Frame>(self.keyboardHead + dir * step, 0,
                                                      editor.state.audio.frames());
                editor.select({std::min(self.keyboardAnchor, self.keyboardHead),
                               std::max(self.keyboardAnchor, self.keyboardHead)});
                self.playhead = self.keyboardHead;
            } else {
                Frame f = std::clamp<Frame>(
                    (dir < 0 ? editor.state.selection.begin : editor.state.selection.end) +
                        dir * step,
                    0, editor.state.audio.frames());
                [self select:{f, f}];
            }
            if (self.playhead < editor.viewStart)
                editor.viewStart = self.playhead;
            if (self.playhead > editor.viewStart + editor.viewLength)
                editor.viewStart = self.playhead - editor.viewLength;
            editor.clampView();
            [self refresh];
        }
        return YES;
    }
    NSString *k = e.charactersIgnoringModifiers.lowercaseString;
    NSDictionary *keys = @{
        @"p" : @35,
        @"," : @35,
        @"x" : @36,
        @"3" : @32,
        @"4" : @33,
        @"m" : @34,
        @"d" : @40,
        @"g" : @41,
        @"r" : @51,
        @"t" : @50
    };
    if (keys[k]) {
        if (!e.isARepeat)
            [self command:keys[k]];
        return YES;
    }
    if ([k isEqualToString:@"q"] || [k isEqualToString:@"w"]) {
        editor.viewStart =
            ([k isEqualToString:@"q"] ? editor.state.selection.begin : editor.state.selection.end) -
            editor.viewLength / 2;
        editor.clampView();
        [self refresh];
        return YES;
    }
    return NO;
}
- (NSMenuItem *)item:(NSString *)title key:(NSString *)key tag:(NSInteger)tag {
    NSMenuItem *i = [[NSMenuItem alloc] initWithTitle:title
                                               action:@selector(command:)
                                        keyEquivalent:key];
    i.target = self;
    i.tag = tag;
    return i;
}
- (void)buildMenu {
    NSMenu *bar = [NSMenu new];
    auto menu = [&](NSString *title) {
        NSMenuItem *i = [NSMenuItem new];
        i.title = title;
        NSMenu *m = [[NSMenu alloc] initWithTitle:title];
        i.submenu = m;
        [bar addItem:i];
        return m;
    };
    NSMenu *app = menu(@"声刻 C++");
    [app addItem:[self item:@"关于声刻 C++" key:@"" tag:1]];
    [app addItem:NSMenuItem.separatorItem];
    NSMenuItem *quit = [[NSMenuItem alloc] initWithTitle:@"退出声刻 C++"
                                                  action:@selector(terminate:)
                                           keyEquivalent:@"q"];
    quit.target = NSApp;
    [app addItem:quit];
    NSMenu *file = menu(@"文件");
    [file addItem:[self item:@"打开音频…" key:@"o" tag:12]];
    NSMenu *recent = [[NSMenu alloc] initWithTitle:@"打开最近使用"];
    NSMenuItem *entry = [NSMenuItem new];
    entry.title = @"打开最近使用";
    entry.submenu = recent;
    [file addItem:entry];
    for (NSURL *url in NSDocumentController.sharedDocumentController.recentDocumentURLs) {
        if ([url.pathExtension.lowercaseString isEqualToString:@"waveproj"])
            continue;
        NSMenuItem *i = [self item:url.lastPathComponent key:@"" tag:90];
        i.representedObject = url;
        [recent addItem:i];
        if (recent.numberOfItems >= 12)
            break;
    }
    [file addItem:NSMenuItem.separatorItem];
    [file addItem:[self item:@"写入并覆盖原文件" key:@"s" tag:15]];
    NSMenuItem *copy = [self item:@"保存为副本…" key:@"s" tag:16];
    copy.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [file addItem:copy];
    [file addItem:[self item:@"删除源文件并保存为 WAV" key:@"" tag:14]];
    NSMenuItem *close = [[NSMenuItem alloc] initWithTitle:@"关闭窗口"
                                                   action:@selector(performClose:)
                                            keyEquivalent:@"w"];
    [file addItem:close];
    NSMenu *edit = menu(@"编辑");
    for (NSArray *p in @[
             @[ @"撤销", @"z", @20 ], @[ @"重做", @"z", @21 ], @[ @"剪切", @"x", @22 ],
             @[ @"复制", @"c", @23 ], @[ @"粘贴", @"v", @24 ], @[ @"全选", @"a", @25 ],
             @[ @"删除选区", @"", @26 ], @[ @"裁剪至选区", @"t", @27 ], @[ @"插入静音…", @"", @28 ]
         ]) {
        NSMenuItem *i = [self item:p[0] key:p[1] tag:[p[2] integerValue]];
        if (i.tag == 21)
            i.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
        NSDictionary *selectors = @{
            @20 : @"undo:",
            @21 : @"redo:",
            @22 : @"cut:",
            @23 : @"copy:",
            @24 : @"paste:",
            @25 : @"selectAll:"
        };
        if (selectors[@(i.tag)]) {
            i.action = NSSelectorFromString(selectors[@(i.tag)]);
            i.target = nil;
        }
        [edit addItem:i];
    }
    NSMenu *audio = menu(@"音频");
    for (NSArray *p in @[
             @[ @"播放 / 停止", @30 ], @[ @"暂停 / 继续", @35 ], @[ @"停止", @31 ],
             @[ @"开始 / 结束录音", @32 ], @[ @"循环播放", @33 ], @[ @"添加标记", @34 ]
         ])
        [audio addItem:[self item:p[0]
                              key:[p[1] integerValue] == 33 ? @"l" : @""
                              tag:[p[1] integerValue]]];
    NSMenu *effects = menu(@"效果");
    for (NSArray *p in @[
             @[ @"淡入", @40 ], @[ @"淡出", @41 ], @[ @"峰值归一化…", @42 ], @[ @"静音", @43 ],
             @[ @"倒放", @44 ], @[ @"反相", @45 ]
         ])
        [effects addItem:[self item:p[0] key:@"" tag:[p[1] integerValue]]];
    NSMenu *workflows = menu(@"工作流");
    [workflows addItem:[self item:@"管理工作流…" key:@"" tag:61]];
    [workflows addItem:NSMenuItem.separatorItem];
    NSMenuItem *empty = [[NSMenuItem alloc] initWithTitle:@"暂无工作流"
                                                   action:nil
                                            keyEquivalent:@""];
    empty.enabled = NO;
    [workflows addItem:empty];
    NSMenu *view = menu(@"显示");
    for (NSArray *p in @[
             @[ @"放大", @50 ], @[ @"缩小", @51 ], @[ @"显示全曲", @52 ], @[ @"缩放至选区", @53 ],
             @[ @"最大化 / 还原窗口", @55 ]
         ])
        [view addItem:[self item:p[0]
                             key:[p[1] integerValue] == 52 ? @"0" : @""
                             tag:[p[1] integerValue]]];
    [menu(@"帮助") addItem:[self item:@"使用说明" key:@"" tag:60]];
    NSApp.mainMenu = bar;
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    switch (item.tag) {
    case 1:
    case 55:
    case 60:
    case 61:
        return YES;
    case 32:
        return !self.busy && !self.panelOpen;
    case 14:
    case 15:
        return [self canEdit] && bool(source) && editor.state.audio.frames();
    case 16:
        return [self canEdit] && editor.state.audio.frames();
    case 22:
    case 23:
    case 26:
    case 27:
    case 40:
    case 41:
    case 53:
        return [self canEdit] && !editor.state.selection.empty();
    default:
        return [self canEdit];
    }
}
- (BOOL)windowShouldClose:(NSWindow *)window {
    if (window == self.notesPanel)
        return [self saveNotes];
    if (window != self.window)
        return YES;
    if (self.busy || self.recording || self.panelOpen || self.activeDrags) {
        [self error:@"请先结束当前操作，再关闭窗口。"];
        return NO;
    }
    if (![self saveNotes]) {
        [self error:@"使用建议未能保存，请检查建议窗口。"];
        return NO;
    }
    [self confirmDiscard:^{
        self.allowQuit = YES;
        [NSApp terminate:nil];
    }];
    return NO;
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {
    if (self.allowQuit)
        return NSTerminateNow;
    if (self.busy || self.recording || self.panelOpen || self.activeDrags) {
        [self error:@"请先结束当前操作，再退出。"];
        return NSTerminateCancel;
    }
    if (![self saveNotes]) {
        [self error:@"使用建议未能保存。"];
        return NSTerminateCancel;
    }
    if (editor.dirty()) {
        [self confirmDiscard:^{
            self.allowQuit = YES;
            [NSApp terminate:nil];
        }];
        return NSTerminateCancel;
    }
    return NSTerminateNow;
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app {
    return YES;
}
- (void)applicationWillTerminate:(NSNotification *)n {
    [self.timer invalidate];
    [self stop];
    if (self.keyMonitor)
        [NSEvent removeMonitor:self.keyMonitor];
    if (self.clickMonitor)
        [NSEvent removeMonitor:self.clickMonitor];
}
@end

#ifdef SK_UI_CHECKS
#include "UIChecks.inc"
#endif

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        app.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        SKApp *delegate = [SKApp new];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
