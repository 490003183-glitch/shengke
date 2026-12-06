#include "AudioDevices.hpp"
#include "AudioFile.hpp"
#include "BranchGraph.hpp"
#include "Core.hpp"
#include "LiveVolume.hpp"
#include "PlaybackFeed.hpp"
#include "BranchPlayback.hpp"
#include "EncryptedAudio.hpp"
#include "KeyAnalysis.hpp"
#include "PeakProtection.hpp"
#include "PitchShift.hpp"
#include "PluginProcess.hpp"
#include "PluginEditorLink.hpp"
#include <map>
#include "ReferenceTone.hpp"
#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <deque>
#include <iostream>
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
    return [NSColor colorWithSRGBRed:33. / 255 green:37. / 255 blue:44. / 255 alpha:1];
}
static void fill(NSRect rect) {
    NSRectFillUsingOperation(rect, NSCompositingOperationSourceOver);
}
// AppKit may fail to supply a requested font. Nullable drawing attributes must never enter an
// NSDictionary literal: one missing attribute would terminate the app during a display pass.
static NSMutableDictionary<NSAttributedStringKey, id> *drawingAttributes(NSFont *font,
                                                                         NSColor *tint) {
    NSMutableDictionary<NSAttributedStringKey, id> *attributes = [NSMutableDictionary new];
    font = font ?: [NSFont systemFontOfSize:12];
    tint = tint ?: NSColor.labelColor;
    if (font)
        attributes[NSFontAttributeName] = font;
    if (tint)
        attributes[NSForegroundColorAttributeName] = tint;
    return attributes;
}
static NSMutableDictionary<NSAttributedStringKey, id> *textAttributes(CGFloat size, NSColor *tint,
                                                                      BOOL mono = NO) {
    if (!std::isfinite(size) || size <= 0)
        size = 12;
    NSFont *font = mono ? [NSFont monospacedDigitSystemFontOfSize:size weight:NSFontWeightRegular]
                        : [NSFont systemFontOfSize:size];
    return drawingAttributes(font ?: [NSFont systemFontOfSize:size], tint);
}
static void label(NSString *s, NSPoint p, CGFloat size, NSColor *c, BOOL mono = NO) {
    [s drawAtPoint:p withAttributes:textAttributes(size, c, mono)];
}
static void line(NSPoint a, NSPoint b, NSColor *c, CGFloat width = 1) {
    [c setStroke];
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth = width;
    [p moveToPoint:a];
    [p lineToPoint:b];
    [p stroke];
}
static void symbol(NSString *, NSRect, NSColor *);
static void textIn(NSString *, NSRect, CGFloat, NSColor *, BOOL, BOOL, NSTextAlignment);
@class SKApp, SKWave, SKRoot, SKKnob;
#include "AutomationCursor.inc"
@interface SKPiano : NSView
@property(weak) SKApp *owner;
@property NSInteger pressedNote;
@property BOOL tracking;
- (NSInteger)noteAt:(NSPoint)point;
- (void)releaseNote;
@end
@interface SKKeyLane : NSView <NSViewToolTipOwner>
@property(weak) SKApp *owner;
@property uint64_t dragRegion;
@property BOOL draggingRight;
@property Frame dragBoundary;
- (NSInteger)boundaryAt:(NSPoint)point;
- (NSInteger)boundaryAt:(NSPoint)point right:(BOOL *)right;
- (Frame)clampedBoundary:(Frame)frame;
- (NSString *)view:(NSView *)view
    stringForToolTip:(NSToolTipTag)tag
               point:(NSPoint)point
            userData:(void *)data;
@end
@interface SKPluginBrowser : NSView <NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate>
@property(weak) SKApp *owner;
@property NSSearchField *search;
@property NSTableView *table;
@property NSTextField *summary;
@property NSArray<NSDictionary *> *rows, *visibleRows;
@property NSString *appliedQuery;
@property(weak) NSButton *insertButton;
- (instancetype)initWithOwner:(SKApp *)owner insertButton:(NSButton *)button;
- (NSDictionary *)selectedPlugin;
- (void)filterPlugins:(id)sender;
@end
@interface SKWindow : NSWindow
@property(weak) SKApp *owner;
@property NSRect normalFrame;
- (void)maximize:(id)sender;
@end
@interface SKNotesView : NSTextView
@property(weak) SKApp *owner;
@property NSURL *assetsDirectory;
- (BOOL)pasteFromBoard:(NSPasteboard *)board;
- (void)loadMarkdown:(NSString *)markdown;
- (NSString *)markdown;
@end
@interface SKKnob : NSView
@property(weak) SKApp *owner;
@property CGFloat lastY;
@property NSTextField *fadeField;
@end
@interface SKWave : NSView <NSDraggingDestination, NSDraggingSource> {
    AutomationCurve volumeDraft;
    BOOL volumeEditing, volumeChanged, volumeEraseGesture;
    NSInteger volumePoint, volumeLane;
    double volumeDragStartY, volumeDragStartDB;
}
@property(weak) SKApp *owner;
@property BOOL overview;
@property NSTrackingArea *automationTracking;
- (void)automationCursor:(NSEventModifierFlags)flags;
@property SKKnob *knob;
@property NSPoint downPoint;
@property BOOL panning, exportCandidate, selecting, draggingFile;
@property NSInteger resizeSide; // -1 for the start, +1 for the end, 0 for a new selection
@property double originalStart, dragX, grabOffset;
@property Frame anchor;
@property NSTimer *autoScrollTimer;
- (Frame)frameAt:(double)x;
- (double)xAt:(double)frame;
- (void)updateKnob;
@end
@interface SKActionButton : NSButton
@property NSString *symbol;
@property NSInteger appearanceKind; // 0 rounded, 1 plain text/icon, 2 toolbar, 3 mint play
@property NSColor *tint;
@property CGFloat symbolSize;
@property BOOL alignLeft;
@end
@interface SKQuickTools : NSView
@property(weak) SKApp *owner;
@property NSArray<NSNumber *> *displayedIDs;
@property NSMutableArray<SKActionButton *> *buttons;
@property SKActionButton *customize;
- (void)refresh;
- (NSMenu *)customizationMenu;
- (void)toggleTool:(id)sender;
@end
@interface SKQuickToolButton : SKActionButton
@property(weak) SKQuickTools *strip;
@end
@interface SKInspector : NSView
@property(weak) SKApp *owner;
@end
@interface SKMeter : NSView
@property(weak) SKApp *owner;
@property NSMutableArray<SKActionButton *> *peakButtons;
- (void)refresh;
@end
@interface SKBusyOverlay : NSView
@property(weak) SKApp *owner;
@property NSProgressIndicator *spinner;
@property NSProgressIndicator *importBar;
@property NSButton *cancelImport;
@end
@interface SKSliderCell : NSSliderCell
@end
@interface SKLoudnessView : NSView
@property(weak) SKApp *owner;
@property NSButton *reset;
- (void)resetReading:(id)sender;
@end
@interface SKRoot : NSView
@property(weak) SKApp *owner;
@property SKWave *wave, *overview;
@property SKKeyLane *keyLane;
@property NSTextField *fileLabel, *formatLabel, *statusLabel, *clockLabel, *playState,
    *monitorLabel, *formatStatus;
@property NSMutableArray<NSButton *> *toolButtons, *saveButtons, *transportButtons, *editButtons;
@property NSMutableArray<NSTextField *> *timeFields;
@property NSSegmentedControl *units, *tabs;
@property NSPopUpButton *amplitude;
@property NSButton *follow, *notes, *mute, *keyExecute;
@property SKQuickTools *quickTools;
@property NSSlider *monitor;
@property NSScrollView *inspectorScroll;
@property SKInspector *inspector;
@property SKMeter *meters;
@property SKLoudnessView *loudnessView;
@property SKBusyOverlay *busyOverlay;
@property NSMutableArray<NSView *> *selectionControls, *markerControls;
@property NSInteger selectedMarkerIndex;
@property uint64_t markerRevision;
@property NSString *markerSignature;
- (instancetype)initWithOwner:(SKApp *)owner;
- (void)refresh;
- (void)refreshTransport;
- (void)refreshMarkers;
@end
@interface SKPromise : NSObject <NSFilePromiseProviderDelegate> {
  @public
    Document audio;
    Range range;
    double gainDB, gainFadeMS;
}
@property NSString *filename;
@property(weak) SKApp *owner;
@end
struct BranchEditor {
    std::shared_ptr<PluginEditorLink> link;
    uint64_t revision=0, space=0, pause=0, opaque=0, requested=0;
};
@interface SKApp : NSObject <NSApplicationDelegate, NSWindowDelegate, NSMenuItemValidation,
                             NSTextViewDelegate, NSPopoverDelegate> {
  @public
    Editor editor;
    std::shared_ptr<ReferenceTone> referenceTone;
    AudioDeviceID referenceDevice;
    int referenceIdleTicks;
    AudioRoute inputRoute, outputRoute;
    AudioDeviceID activeOutput;
    int routeCheckTicks;
    std::shared_ptr<InputRecorder> capture;
    std::vector<AudioDevice> settingsDevices;
    std::optional<Source> source;
    std::unique_ptr<Notes> notesStore;
    Document playback;
    std::shared_ptr<LiveVolume> liveVolume;
    std::shared_ptr<PlaybackFeed> playbackFeed;
    LoudnessReading loudnessReading;
    uint64_t loudnessDisplayEpoch;
    std::shared_ptr<BranchPlayback> branchAudio;
    std::optional<Frame> keyAuditionOrigin;
    std::shared_ptr<PitchStream> keyStream;
    std::shared_ptr<std::atomic<bool>> keyPlaybackCancellation;
    bool branchQuitPrompt;
    bool keyRenderPending, keyPlaybackStarted, keyPlaybackMode, playbackDrained;
    Range keyGainRange;
    double keyGainDB, keyGainFadeMS;
    Frame keyMeterFrames;
    std::deque<PlaybackMeter> keyPlaybackMeters;
#ifdef SK_UI_CHECKS
    std::vector<float> keyScheduledSamples;
    bool keyRenderedOffMain;
    std::vector<float> volumeScheduledSamples;
    bool volumeRenderedOffMain;
#endif
    Range playRange;
    Frame scheduled, origin, lastMeterElapsed;
    std::optional<std::pair<double, double>> previousView;
    uint64_t generation;
    int outstanding;
    std::vector<Encoding> formats;
    float meter[2], holds[2];
    bool clipped[2];
    std::shared_ptr<std::atomic<bool>> pitchCancellation;
    std::shared_ptr<std::atomic<bool>> importCancellation;
    std::shared_ptr<std::atomic<double>> importProgress;
    std::shared_ptr<std::atomic<bool>> keyCancellation;
    std::shared_ptr<std::atomic<double>> keyProgress;
    uint64_t keyGeneration, keySourceRevision, selectedKeyID;
    uint64_t targetKeyID;
    Range keyCreationGap;
    Range keyCreationAnalysisRange;
    MusicalKey keyCreationDetected;
    uint64_t keyCreationGeneration, keyCreationSourceRevision;
    std::shared_ptr<std::atomic<bool>> keyCreationCancellation;
    std::shared_ptr<std::atomic<double>> keyCreationProgress;
    int defaultTargetDo;
    Document parallelSource;
    Range parallelRange;
    std::shared_ptr<std::atomic<bool>> parallelCancellation;
    std::shared_ptr<std::atomic<double>> parallelProgress;
    uint64_t parallelGeneration;
    BranchGraph branchGraph;
    std::map<std::string,BranchEditor> branchEditors;
    double editorSnapshotDeadline;
    bool usingEditorSnapshot, branchStartPaused;

    BranchSources branchBases;
    PreviewTracks branchTracksAudio;
    bool branchLivePlayback;
    std::array<float, 3> branchMeter;
    Frame branchCursor;
    double branchViewStart, branchViewLength;
}
@property SKWindow *window;
@property SKRoot *root;
@property(copy) NSArray<NSNumber *> *quickToolIDs;
@property NSPanel *workflow;
@property NSPanel *pitchPanel;
@property NSView *keyInspector;
@property NSPopover *keyTargetPopover;
@property NSTextField *keyTargetField, *keyTargetSummary, *keyPlanSummary;
@property NSButton *keyTargetSet;
@property NSTextField *keySemitoneField;
@property NSButton *keySemitoneDown, *keySemitoneUp;
@property BOOL keyTargetUsesSemitones;
@property NSComboBox *keyCurrentField;
@property NSButton *keyCurrentConfirm;
@property NSPopover *keyCreatePopover;
@property NSComboBox *keyCreateValue;
@property NSTextField *keyCreateStart, *keyCreateEnd, *keyCreateStatus;
@property NSButton *keyCreateButton;
@property NSProgressIndicator *keyCreateIndicator;
@property BOOL keyCreationBusy;
@property SKPiano *keyPiano;
@property AVAudioEngine *referenceEngine;
@property AVAudioSourceNode *referenceNode;
@property NSView *branchWorkspace, *branchMasterRack;
@property NSPopUpButton *branchMasterMenu;
@property NSButton *branchMasterAdd, *branchMasterEdit;
@property NSPopover *branchPopover;
@property NSTextField *presetName;
@property NSURL *activePresetURL, *pendingOverwriteURL;
@property BOOL branchApplying;
@property NSView *branchResultBanner;
@property NSTextField *branchResultLabel;
@property NSProgressIndicator *branchResultProgress;
@property NSInteger branchMasterIndex;
@property NSInteger branchSaveTag;
@property NSTextField *parallelStatus;
@property NSMutableArray<NSButton *> *parallelAuditions;
@property NSButton *parallelApply, *parallelStop;
@property NSMutableArray<NSView *> *branchTracks;
@property NSProgressIndicator *branchIndicator;
@property NSTextField *branchPointTime, *branchPointValue, *branchPointLabel;
@property NSInteger branchSelectedTrack, branchSelectedPoint;
@property BOOL branchBusy;
@property(copy) void (^afterEditorSnapshot)(void);
@property BOOL branchInputInvalid;
@property NSTextField *keyWindowField, *keyMinimumField, *keyStatus;
@property NSButton *keyApply, *keyConfirm, *keyAudition;
@property NSProgressIndicator *keyIndicator;
@property NSComboBox *keyCorrection;
@property NSTextField *keyStart, *keyEnd, *keyRegionInfo;
@property BOOL analysingKeys;
@property NSPopUpButton *pitchMode, *pitchScope;
@property NSComboBox *pitchSource, *pitchTarget;
@property NSMenu *pluginsMenu;
@property NSPanel *pluginPanel;
@property SKPluginBrowser *pluginBrowser;
@property(weak) SKPluginBrowser *pluginInsertBrowser;
@property BOOL scanningPlugins;
@property NSArray<NSDictionary *> *installedPlugins;
@property NSTextField *pitchField, *pitchStatus;
@property NSButton *pitchDown, *pitchUp;
@property NSButton *pitchApply, *pitchPreview;
@property NSView *notesOverlay;
@property SKNotesView *notesText;
@property NSTextField *notesStatus;
@property AVAudioEngine *engine;
@property AVAudioPlayerNode *player;
@property NSPanel *settingsPanel;
@property NSPopUpButton *inputDevice, *outputDevice, *inputMode, *outputMode;
@property NSPopUpButton *inputLeft, *inputRight, *outputLeft, *outputRight;
@property NSTextField *settingsStatus;
@property BOOL requestingRecordingPermission;
@property NSURL *recordingURL;
@property NSTimer *timer;
@property BOOL volumeCommitPending;
@property NSString *fileName;
@property NSString *status;
@property BOOL busy, playing, paused, recording, loop, muted, previewing, panelOpen, allowQuit,
    follow;
@property BOOL importing;
@property Frame playhead;
@property float volume;
@property NSInteger activeDrags;
@property NSURL *pendingURL;
@property(copy) void (^afterSave)(void);
@property NSSavePanel *savePanel;
@property NSPopUpButton *formatPicker, *outputRatePicker;
@property NSString *previousExtension;
@property id keyMonitor;
@property id modifierMonitor;
@property id clickMonitor;
@property NSString *renderPath;
@property Frame keyboardAnchor, keyboardHead;
@property BOOL keyboardSelection, applyingSelection;
- (void)command:(id)sender;
- (void)rememberView;
- (void)tabChanged:(id)sender;
- (void)markerJump:(id)sender;
- (void)markerMenu:(id)sender;
- (void)refresh;
- (BOOL)canEdit;
- (void)error:(NSString *)message;
- (void)stop;
- (void)playFrom:(Frame)start range:(Range)range document:(Document)document preview:(BOOL)preview;
- (void)playFrom:(Frame)start
           range:(Range)range
        document:(Document)document
         preview:(BOOL)preview
     pendingKeys:(BOOL)pendingKeys;
- (void)beginPlayback:(Frame)start
                range:(Range)range
             document:(Document)document
              preview:(BOOL)preview
          pendingKeys:(BOOL)pendingKeys;
- (void)fillPlayback;
- (void)syncPlaybackStatus;
- (void)select:(Range)range;
- (void)flushGain;
- (void)loadURL:(NSURL *)url;
- (void)openURL:(NSURL *)url;
- (BOOL)confirmDiscard:(void (^)(void))next;
- (void)saveCopy;
- (void)overwrite;
- (void)showNotes;
- (BOOL)saveNotes;
- (BOOL)dismissNotesForEvent:(NSEvent *)event;
- (void)closeDocument:(id)sender;
- (void)clearCurrentFile;
- (void)acceptDrop:(NSURL *)url;
- (void)perform:(NSString *)text task:(std::function<void()>)task completion:(void (^)(void))done;
- (void)editWith:(std::function<void(Editor &)>)action;
@end

@interface SKApp (Import)
- (void)loadImportedURL:(NSURL *)url;
- (void)cancelMusicImport:(id)sender;
@end

@interface SKApp (Settings)
- (void)showAudioSettings;
- (void)settingsChanged:(id)sender;
- (void)reloadDevices:(id)sender;
- (void)applyAudioSettings:(id)sender;
- (void)cancelAudioSettings:(id)sender;
- (void)loadPreferences;
- (void)savePreferences;
- (NSURL *)preferencesURL;
- (void)gainFadeChanged:(id)sender;
- (void)configureOutput:(const AudioRoute &)route;
@end

@interface SKApp (Parallel)
- (void)zoomBranchBy:(double)factor anchor:(double)anchor;
- (void)showParallel;
- (void)parallelAudition:(id)sender;
- (void)parallelApplyAction:(id)sender;
- (void)cancelParallel:(id)sender;
- (void)stopParallel:(id)sender;
- (void)refreshParallelMeters;
- (void)showBranchResultProgress:(BOOL)show;
- (void)setParallelControlsEnabled:(BOOL)enabled;
- (void)branchChanged;
- (void)branchEffectsChanged;
- (void)refreshMasterRack;
- (void)bakeBranchTrack:(id)sender;
- (void)branchEdit:(id)sender;
- (void)syncBranchEditors;
- (HostedEffect *)branchEffectForEditor:(const std::string &)path;
- (void)writeBranchPreset:(NSURL *)url;
- (BOOL)captureEditorsForBus:(NSInteger)bus then:(void (^)(void))action;
- (void)seekBranch:(Frame)cursor;
- (void)startBranchPreviewAtCursor;
- (void)branchSavePreset:(id)sender;
- (void)branchLoadPreset:(id)sender;
#ifdef SK_UI_CHECKS
- (std::vector<float>)branchPlaybackSamples:(Range)range;
#endif
- (void)branchInsert:(id)sender;
- (void)commitPluginChoice:(NSButton *)sender;
- (void)loadBranchPresetURL:(NSURL *)url;
- (void)refreshPresetList;
- (void)branchRemove:(id)sender;
- (void)branchPointChanged:(id)sender;
- (void)branchSelectTrack:(NSInteger)track point:(NSInteger)point;
- (void)probeBranchEffect:(HostedEffect)effect track:(NSInteger)track;
- (void)applyBranchMix;
- (void)branchTransport:(NSInteger)tag;
@end

#ifdef SK_UI_CHECKS
@interface SKApp (LoudnessControlChecks)
- (void)runLoudnessControlChecks;
@end
@interface SKApp (PlaybackChecks)
- (void)runPlaybackChecks;
@end
@interface SKApp (LiveVolumeChecks)
- (void)runLiveVolumeChecks;
@end
@interface SKApp (GainControlChecks)
- (void)runGainControlChecks;
@end
@interface SKApp (BranchControlChecks)
- (void)runBranchControlChecks;
@end
@interface SKApp (BranchEditorChecks)
- (void)runBranchEditorChecks;
- (void)runBranchFeedbackChecks;
@end
@interface SKApp (BranchRackChecks)
- (void)runBranchRackChecks;
@end
@interface SKApp (BranchChecks)
- (void)runBranchWorkspaceChecks;
@end
@interface SKApp (ModeFeedbackChecks)
- (void)runModeFeedbackChecks;
@end
@interface SKApp (KeyDefinitionChecks)
- (void)runKeySplitChecks;
- (void)runKeyDefinitionChecks;
- (void)runKeyTargetControlChecks;
@end
#endif

@interface SKApp (Transpose)
- (void)showTranspose;
- (void)transposeAction:(id)sender;
- (void)cancelTranspose:(id)sender;
- (void)pitchValueChanged:(id)sender;
- (void)updatePitchSummary;
- (std::vector<PitchOperation>)currentPitchPlan;
@end

@interface SKApp (ReferenceKeyboard)
- (BOOL)pressReferenceNote:(NSInteger)note;
- (void)releaseReferenceNote;
- (void)updateReferenceAudio;
@end
@interface SKApp (KeyTools)
- (void)applyKeyAnalysis:(id)sender;
- (void)updateKeyPanel;
- (void)chooseKeyRegion:(uint64_t)identifier;
- (void)chooseKeyRegion:(uint64_t)identifier keepingPlayback:(BOOL)keep;
- (void)restoreKeySelectionAfterHistory;
- (void)confirmSelectedKey:(id)sender;
- (void)auditionSelectedKey:(id)sender;
- (void)moveKeyBoundary:(uint64_t)identifier frame:(Frame)frame right:(BOOL)right;
- (void)fillKeyRegionFields:(uint64_t)identifier;
@end
@interface SKApp (KeySidebar)
- (void)ensureKeyInspector;
- (void)showKeyAnalysis;
- (BOOL)keyInspectorVisible;
- (void)showKeyTarget:(uint64_t)identifier at:(NSRect)rect;
- (void)showKeyCreationAt:(Frame)frame rect:(NSRect)rect;
- (void)createSelectedKeyRegion:(id)sender;
- (void)startKeyCreationAnalysis;
- (void)cancelKeyCreationAnalysis;
- (void)correctPopoverKey:(id)sender;
- (void)updateKeyTargetSummary;
- (KeyTarget)keyTargetDraft;
- (void)stepKeyTarget:(id)sender;
- (void)setSelectedKeyTarget:(id)sender;
- (void)deleteSelectedKeyRegion:(id)sender;
- (void)splitSelectedKeyRegion:(NSButton *)sender;
- (void)executeKeyTargets:(id)sender;
@end
@interface SKApp (Plugins)
- (void)refreshPlugins:(id)sender;
- (void)pluginInfo:(NSMenuItem *)sender;
- (void)showPluginList:(id)sender;
@end

#ifdef SK_UI_CHECKS
@interface SKApp (KeyStreamingChecks)
- (void)runKeyStreamingChecks;
@end
@interface SKApp (KeyFeedbackChecks)
- (void)runKeyFeedbackChecks;
@end
@interface SKApp (ImportUIChecks)
- (void)runImportUIChecks;
@end
@interface SKApp (KeyWorkflowChecks)
- (void)runKeyWorkflowChecks;
@end
@interface SKApp (UIChecks)
- (void)runPeakProtectionChecks;
- (void)runQuickToolsChecks;
- (void)runUndoShortcutChecks;
- (void)runWaveScaleChecks;
- (void)runUIChecks;
@end
@interface SKApp (NotesChecks)
- (void)runNotesChecks;
@end
@interface SKApp (FeedbackChecks)
- (void)runFeedbackChecks;
- (void)runTrackFeedbackChecks;
- (void)runSelectionEdgeChecks;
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
    if ([self.firstResponder isKindOfClass:NSTextView.class]) {
        [((NSTextView *)self.firstResponder).undoManager undo];
        return;
    }
    [self.owner command:@20];
}
- (void)redo:(id)sender {
    if ([self.firstResponder isKindOfClass:NSTextView.class]) {
        [((NSTextView *)self.firstResponder).undoManager redo];
        return;
    }
    [self.owner command:@21];
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    // Audio history lives in Editor, not NSWindow's NSTextView/NSUndoManager history.
    // NSTextView may forward undo/redo to its window, so route its history explicitly.
    if ([self.firstResponder isKindOfClass:NSTextView.class]) {
        NSUndoManager *history = ((NSTextView *)self.firstResponder).undoManager;
        if (item.action == @selector(undo:)) {
            item.title = history.undoMenuItemTitle ?: @"撤销";
            return history.canUndo;
        }
        if (item.action == @selector(redo:)) {
            item.title = history.redoMenuItemTitle ?: @"重做";
            return history.canRedo;
        }
    }
    if (item.action == @selector(undo:)) {
        item.title = @"撤销";
        return [self.owner canEdit] && self.owner->editor.canUndo();
    }
    if (item.action == @selector(redo:)) {
        item.title = @"重做";
        return [self.owner canEdit] && self.owner->editor.canRedo();
    }
    return [super validateMenuItem:item];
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
#include "NotesView.inc"
@implementation SKKnob
- (instancetype)initWithFrame:(NSRect)frame {
    if (self = [super initWithFrame:frame]) {
        self.fadeField = [[NSTextField alloc] initWithFrame:NSMakeRect(158, 9, 64, 23)];
        self.fadeField.font = [NSFont monospacedDigitSystemFontOfSize:12
                                                               weight:NSFontWeightRegular];
        self.fadeField.alignment = NSTextAlignmentRight;
        self.fadeField.stringValue = @"15";
        self.fadeField.toolTip =
            @"两侧增益过渡时长，0–5000 ms；短选区自动限制为半段。0 表示关闭平滑。";
        [self.fadeField setAccessibilityLabel:@"选区音量过渡时长，毫秒"];
        [self addSubview:self.fadeField];
    }
    return self;
}
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)dirty {
    auto &a = self.owner->editor;
    [color(.12, .12, .12, .97) setFill];
    NSBezierPath *shape = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 1, 1)
                                                          xRadius:16
                                                          yRadius:16];
    [shape fill];
    [[mint() colorWithAlphaComponent:.7] setStroke];
    [shape stroke];
    [color(1, 1, 1, .2) setStroke];
    NSBezierPath *circle = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(10, 8, 24, 24)];
    circle.lineWidth = 2;
    [circle stroke];
    double angle =
        (-90 + std::clamp(a.pendingDB / 24 * 135, -135., 135.)) * 3.141592653589793 / 180;
    line(NSMakePoint(22, 20), NSMakePoint(22 + 9 * cos(angle), 20 + 9 * sin(angle)), mint(), 2);
    label(@"过渡", NSMakePoint(125, 12), 11, NSColor.secondaryLabelColor);
    label(@"ms", NSMakePoint(228, 12), 11, NSColor.secondaryLabelColor);
    label([NSString stringWithFormat:@"%+.1f dB", a.pendingDB], NSMakePoint(42, 12), 12,
          NSColor.whiteColor, YES);
}
- (void)otherMouseDown:(NSEvent *)e {
    [self mouseDown:e];
}
- (void)otherMouseDragged:(NSEvent *)e {
    [self mouseDragged:e];
}
- (BOOL)accessibilityPerformIncrement {
    if (![self.owner canEdit])
        return NO;
    [self.window makeFirstResponder:self.owner.root.wave];
    self.owner->editor.adjustGain(.5);
    [self.owner refresh];
    return YES;
}
- (BOOL)accessibilityPerformDecrement {
    if (![self.owner canEdit])
        return NO;
    [self.window makeFirstResponder:self.owner.root.wave];
    self.owner->editor.adjustGain(-.5);
    [self.owner refresh];
    return YES;
}
- (void)scrollWheel:(NSEvent *)e {
    if (![self.owner canEdit] || e.momentumPhase != NSEventPhaseNone)
        return;
    double step = e.hasPreciseScrollingDeltas ? .05 : .5;
    if (e.modifierFlags & NSEventModifierFlagShift)
        step *= .2;
    double axis = e.scrollingDeltaY;
    if ((e.modifierFlags & NSEventModifierFlagShift) && axis == 0)
        axis = e.scrollingDeltaX;
    if (axis == 0)
        return;
    [self.window makeFirstResponder:self.owner.root.wave];
    self.owner->editor.adjustGain((e.hasPreciseScrollingDeltas ? axis
                                   : axis > 0                  ? 1
                                   : axis < 0                  ? -1
                                                               : 0) *
                                  step);
    [self.owner refresh];
}
- (void)mouseDown:(NSEvent *)e {
    if (![self.owner canEdit])
        return;
    [self.window makeFirstResponder:self.owner.root.wave];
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
#include "WaveVolume.inc"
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
- (double)left {
    return self.overview ? 8 : 48;
}
- (double)plotWidth {
    return std::max(1., self.bounds.size.width - [self left] - 12);
}
- (double)start {
    return self.overview ? 0 : self.owner->editor.viewStart;
}
- (double)length {
    return self.overview ? std::max<Frame>(1, self.owner->editor.state.audio.frames())
                         : self.owner->editor.viewLength;
}
- (Frame)frameAt:(double)x {
    return std::clamp<Frame>(
        llround([self start] + (x - [self left]) / [self plotWidth] * [self length]), 0,
        self.owner->editor.state.audio.frames());
}
- (double)xAt:(double)f {
    return [self left] + (f - [self start]) / [self length] * [self plotWidth];
}
- (void)updateKnob {
    auto &a = self.owner->editor;
    double left = std::max(48., [self xAt:a.state.selection.begin]),
           right = std::min(self.bounds.size.width - 12, [self xAt:a.state.selection.end]);
    self.knob.owner = self.owner;
    self.knob.fadeField.delegate = (id<NSTextFieldDelegate>)self.owner;
    self.knob.fadeField.target = self.owner;
    self.knob.fadeField.action = @selector(gainFadeChanged:);
    self.knob.fadeField.enabled = [self.owner canEdit];
    if (!self.knob.fadeField.currentEditor)
        self.knob.fadeField.stringValue = [NSString stringWithFormat:@"%g", a.gainFadeMS];
    [self.knob setAccessibilityRole:NSAccessibilitySliderRole];
    [self.knob setAccessibilityLabel:@"选区音量"];
    [self.knob setAccessibilityValue:[NSString stringWithFormat:@"%+.1f dB", a.pendingDB]];
    self.knob.hidden = self.overview || a.state.selection.empty() || right <= left;
    self.knob.frame = NSMakeRect(
        std::clamp((left + right) / 2 - 128, 48., std::max(48., self.bounds.size.width - 272)), right - left < 280 ? 55 : 36,
        256, 40);
    self.knob.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    [color(.065, .081, .10) setFill];
    fill(self.bounds);
    auto &a = self.owner->editor;
    SKWave *mainWave = self.owner.root.wave;
    BOOL drafting = mainWave->volumeEditing;
    const auto &draft = mainWave->volumeDraft;
    const auto &d = drafting && a.state.volumeBase ? *a.state.volumeBase : a.state.audio;
    double left = [self left], w = [self plotWidth], right = self.bounds.size.width - 12;
    double top = self.overview ? 7 : 34, bottom = self.bounds.size.height - (self.overview ? 7 : 8);
    if (!d.frames()) {
        if (!self.overview) {
            double mid = self.bounds.size.width / 2, y = self.bounds.size.height / 2;
            symbol(@"waveform.path", NSMakeRect(mid - 32, y - 133, 64, 64),
                   [mint() colorWithAlphaComponent:.8]);
            textIn(@"直接从音频文件开始", NSMakeRect(20, y - 40, self.bounds.size.width - 40, 33),
                   23, NSColor.labelColor, NO, NO, NSTextAlignmentCenter);
            textIn(@"在 Finder 右键音频 → 打开方式 → 声刻，或把文件拖到这里",
                   NSMakeRect(20, y + 13, self.bounds.size.width - 40, 24), 13,
                   NSColor.secondaryLabelColor, NO, NO, NSTextAlignmentCenter);
            NSArray *icons = @[ @"checkmark.circle", @"doc.on.doc", @"waveform" ],
                    *titles = @[ @"原编码覆盖", @"副本可选格式", @"转为 WAV" ];
            for (int i = 0; i < 3; ++i) {
                double x = mid - 174 + i * 126;
                symbol(icons[i], NSMakeRect(x, y + 63, 14, 14), NSColor.secondaryLabelColor);
                label(titles[i], NSMakePoint(x + 20, y + 63), 12, NSColor.secondaryLabelColor);
            }
        }
        return;
    }
    if (!self.overview) {
        BOOL samples = [self length] < d.rate * .01;
        double unit = samples ? 1 : d.rate;
        std::vector<double> options =
            samples ? std::vector<double>{1, 2, 5, 10, 20, 50, 100, 200, 500, 1000}
                    : std::vector<double>{.0001, .0002, .0005, .001, .002, .005, .01,  .02,
                                          .05,   .1,    .2,    .5,   1,    2,    5,    10,
                                          15,    30,    60,    120,  300,  600,  1800, 3600};
        double desired = [self length] / unit / (w / 110), step = options.back();
        for (double option : options)
            if (option >= desired) {
                step = option;
                break;
            }
        for (double tick = floor([self start] / unit / step) * step;
             tick <= ([self start] + [self length]) / unit; tick += step) {
            double x = [self xAt:llround(tick * unit)];
            if (x < left)
                continue;
            line(NSMakePoint(x, 24), NSMakePoint(x, self.bounds.size.height), color(1, 1, 1, .065));
            NSString *text = samples ? [NSString stringWithFormat:@"%lld smp", llround(tick)]
                                     : ns(timeText(tick));
            if (x + 5 +
                    [text sizeWithAttributes:textAttributes(10, color(1, 1, 1, .5), YES)].width <=
                right)
                label(text, NSMakePoint(x + 5, 8), 10, color(1, 1, 1, .5), YES);
        }
        double x1 = std::max(left, [self xAt:a.state.selection.begin]),
               x2 = std::min(right, [self xAt:a.state.selection.end]);
        if (x2 > x1 && !a.state.selection.empty()) {
            [color(.40, .87, .74, .13) setFill];
            fill(NSMakeRect(x1, top, x2 - x1, self.bounds.size.height - top));
            [color(.40, .87, .74, .65) setStroke];
            [[NSBezierPath
                bezierPathWithRect:NSMakeRect(x1, top, x2 - x1, self.bounds.size.height - top - 1)]
                stroke];
        }
    }
    int lanes = self.overview ? 1 : d.channels;
    double height = (bottom - top) / lanes;
    for (int c = 0; c < lanes; ++c) {
        double y = top + c * height, center = y + height / 2;
        // +/-1 (0 dBFS) reaches the drawable lane edges at 1x, with only a 4pt inset.
        double fullScale = std::max(1., height / 2 - 4),
               amp = fullScale * (self.overview ? 1 : a.scale);
        line(NSMakePoint(left, center), NSMakePoint(right, center), color(1, 1, 1, .12));
        if (!self.overview) {
            label(d.channels == 1 ? @"MONO"
                  : c             ? @"R"
                                  : @"L",
                  NSMakePoint(12, y + 12), 11, color(1, 1, 1, .6), YES);
            for (double v : {1., .5, -.5, -1.}) {
                double gy = center - v * fullScale;
                label([NSString stringWithFormat:@"%.0f", 20 * log10(std::abs(v) / a.scale)],
                      NSMakePoint(12, gy - 5), 9, color(1, 1, 1, .25), YES);
                line(NSMakePoint(left, gy), NSMakePoint(right, gy), color(1, 1, 1, .035));
            }
        }
        NSColor *waveColor = c ? color(.43, .66, .94) : color(.36, .84, .72);
        [[waveColor colorWithAlphaComponent:self.overview ? .65 : .94] setStroke];
        NSBezierPath *path = [NSBezierPath bezierPath];
        path.lineWidth = self.overview ? 1 : 1.1;
        [NSGraphicsContext saveGraphicsState];
        [[NSBezierPath bezierPathWithRect:NSMakeRect(left, y + 3, w, height - 6)] addClip];
        if (!self.overview && [self length] / w < 1) {
            Frame first = std::max<Frame>(0, Frame([self start]) - 1),
                  last = std::min(d.frames(), Frame(ceil([self start] + [self length])) + 2);
            auto data = d.samples({first, last});
            for (Frame f = first; f < last; ++f) {
                float value =
                    data[size_t(f - first) * d.channels + c] *
                    gainMultiplier(f, a.state.selection, a.pendingDB, d.rate, a.gainFadeMS);
                if (drafting) value *= curveGain(draft.at(f));
                NSPoint p = NSMakePoint([self xAt:f], center - value * amp);
                if (f == first)
                    [path moveToPoint:p];
                else
                    [path lineToPoint:p];
                if ([self length] < 150) {
                    [waveColor setFill];
                    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x - 2, p.y - 2, 4, 4)]
                        fill];
                }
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
                auto peak = drafting ? volumePeak(d, {first, last}, c, draft)
                                          : d.peak({first, last}, c);
                if (self.overview && d.channels == 2)
                    peak.add(drafting ? volumePeak(d, {first, last}, 1, draft) : d.peak({first, last}, 1));
                float gain = gainMultiplier((first + last) / 2, a.state.selection, a.pendingDB,
                                            d.rate, a.gainFadeMS);
                double hi = std::clamp(center - peak.high * gain * amp, y + 4, y + height - 4),
                       lo = std::clamp(center - peak.low * gain * amp, y + 4, y + height - 4);
                [path moveToPoint:NSMakePoint(left + pixel + .5, hi)];
                [path lineToPoint:NSMakePoint(left + pixel + .5, std::max(hi + .6, lo))];
            }
        [path stroke];
        [NSGraphicsContext restoreGraphicsState];
    }
    [self drawVolume];
    for (auto &m : d.markers) {
        double x = [self xAt:m.frame];
        if (x < left || x > right)
            continue;
        line(NSMakePoint(x, top), NSMakePoint(x, bottom), color(1, .6, .2, .55));
        if (!self.overview)
            label(ns(m.name), NSMakePoint(x + 5, top + 5), 10, NSColor.systemOrangeColor, YES);
    }
    if (self.overview) {
        double x = [self xAt:a.viewStart],
               width = a.viewLength / std::max<Frame>(1, d.frames()) * w;
        [color(.4, .87, .74, .09) setFill];
        fill(NSMakeRect(x, 2, std::max(3., width), self.bounds.size.height - 4));
        [color(.4, .87, .74, .8) setStroke];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x, 2, std::max(3., width),
                                                            self.bounds.size.height - 4)
                                         xRadius:3
                                         yRadius:3] stroke];
    } else {
        if (!a.state.selection.empty())
            for (Frame f : {a.state.selection.begin, a.state.selection.end}) {
                double x = [self xAt:f];
                if (x >= left && x <= right) {
                    line(NSMakePoint(x, top), NSMakePoint(x, bottom), [mint() colorWithAlphaComponent:.85]);
                    [mint() setFill];
                    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x - 3, top, 6, 18)
                                                     xRadius:2
                                                     yRadius:2] fill];
                }
            }
        double x = [self xAt:self.owner.playhead];
        if (x >= left && x <= right) {
            line(NSMakePoint(x, top - 6), NSMakePoint(x, self.bounds.size.height),
                 color(1, 1, 1, .9));
            [NSColor.whiteColor setFill];
            NSBezierPath *arrow = [NSBezierPath bezierPath];
            [arrow moveToPoint:NSMakePoint(x - 4, top - 7)];
            [arrow lineToPoint:NSMakePoint(x + 4, top - 7)];
            [arrow lineToPoint:NSMakePoint(x, top)];
            [arrow closePath];
            [arrow fill];
        }
    }
    [self updateKnob];
}
- (NSInteger)selectionEdgeAt:(NSPoint)p {
    if (self.overview || !self.owner || ![self.owner canEdit] || p.y < 34 ||
        p.y > NSMaxY(self.bounds)) return 0;
    const auto range = self.owner->editor.state.selection;
    if (range.empty()) return 0;
    const double left = [self left], right = left + [self plotWidth];
    auto distance = [&](Frame frame) {
        const double x = [self xAt:frame];
        return x >= left && x <= right ? std::abs(p.x - x) : INFINITY;
    };
    const double startDistance = distance(range.begin), endDistance = distance(range.end);
    if (std::min(startDistance, endDistance) > 7) return 0;
    return startDistance <= endDistance ? -1 : 1;
}
- (void)dragSelectionToX:(double)x {
    const Frame frame = [self frameAt:x - self.grabOffset];
    if (!self.resizeSide) {
        [self.owner select:{std::min(frame, self.anchor), std::max(frame, self.anchor)}];
        return;
    }
    auto &editor = self.owner->editor;
    const Range range = self.resizeSide < 0 ? Range{std::min(frame, self.anchor - 1), self.anchor}
                                            : Range{self.anchor, std::max(frame, self.anchor + 1)};
    if (range.begin == editor.state.selection.begin && range.end == editor.state.selection.end) return;
    editor.select(range);
    if (!self.owner.playing && !self.owner.paused) self.owner.playhead = range.begin;
    self.owner.keyboardSelection = NO;
    [self.owner refresh];
}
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
    NSPoint p = [self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil];
    [self automationCursor:flags at:p];
}
- (void)automationCursor:(NSEventModifierFlags)flags at:(NSPoint)p {
    if (self.overview) return;
    if (!self.knob.hidden && NSPointInRect(p, self.knob.frame)) [NSCursor.resizeUpDownCursor set];
    else if (flags & NSEventModifierFlagOption) [automationEraserCursor() set];
    else if (self.resizeSide || [self selectionEdgeAt:p]) [NSCursor.resizeLeftRightCursor set];
    else {
        NSInteger lane = 0;
        NSInteger hit = [self.owner canEdit] ? [self volumeHit:p lane:&lane] : -2;
        [(hit >= 0 ? NSCursor.openHandCursor : hit == -1 ? automationPencilCursor() : NSCursor.IBeamCursor) set];
    }
}
- (void)resetCursorRects {
    [super resetCursorRects];
    if (!self.overview) {
        [self addCursorRect:self.bounds cursor:(NSEvent.modifierFlags & NSEventModifierFlagOption) ? automationEraserCursor() : NSCursor.IBeamCursor];
        if (!self.knob.hidden)
            [self addCursorRect:self.knob.frame cursor:NSCursor.resizeUpDownCursor];
    }
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) {
        [self rightMouseDown:event];
        return;
    }
    if (![self.owner canEdit] || !self.owner->editor.state.audio.frames())
        return;
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    const BOOL erasing = (event.modifierFlags & NSEventModifierFlagOption) != 0;
    NSInteger hit = erasing ? 0 : [self selectionEdgeAt:point];
    if (!self.overview && !hit && [self beginVolume:event]) return;
    [self.window makeFirstResponder:self];
    [self.owner flushGain];
    auto &a = self.owner->editor;
    auto r = a.state.selection;
    const BOOL extend = !self.overview && !r.empty() && (event.modifierFlags & NSEventModifierFlagShift);
    self.resizeSide = hit;
    if (!hit && extend)
        self.resizeSide = std::abs(point.x - [self xAt:r.begin]) <= std::abs(point.x - [self xAt:r.end]) ? -1 : 1;
    if (!self.resizeSide) [self.owner stop];
    self.grabOffset = hit ? point.x - [self xAt:hit < 0 ? r.begin : r.end] : 0;
    self.downPoint = point;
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
    if (event.clickCount == 2 && !hit) {
        self.resizeSide = 0;
        [self.owner select:{0, a.state.audio.frames()}];
        return;
    }
    if (self.panning)
        return;
    Frame f = [self frameAt:self.downPoint.x];
    if (!self.resizeSide && f >= r.begin && f < r.end && self.downPoint.y >= 34) {
        self.exportCandidate = YES;
        self.anchor = f;
        return;
    }
    self.anchor = self.resizeSide < 0 ? r.end : self.resizeSide > 0 ? r.begin : f;
    if (self.resizeSide) [NSCursor.resizeLeftRightCursor set];
    if (!hit) [self dragSelectionToX:self.downPoint.x];
    __weak SKWave *weak = self;
    self.autoScrollTimer = [NSTimer
        timerWithTimeInterval:.03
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
                                         [s dragSelectionToX:s.dragX];
                                     }
                                 }];
    [NSRunLoop.mainRunLoop addTimer:self.autoScrollTimer forMode:NSRunLoopCommonModes];
}
- (void)mouseDragged:(NSEvent *)e {
    if (volumeEraseGesture) return;
    if (volumeEditing) { [self dragVolume:e]; return; }
    if (!self.owner->editor.state.audio.frames() || ![self.owner canEdit] || self.draggingFile)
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
        delegate->gainFadeMS = a.gainFadeMS;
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
    } else if (self.resizeSide || abs(p.x - self.downPoint.x) >= 3 || self.selecting) {
        self.selecting = YES;
        [self dragSelectionToX:p.x];
    }
}
- (void)mouseUp:(NSEvent *)e {
    if (volumeEraseGesture) { volumeEraseGesture = NO; return; }
    if (volumeEditing) { [self finishVolume]; return; }
    [self.autoScrollTimer invalidate];
    self.autoScrollTimer = nil;
    if (self.resizeSide && self.selecting && [self.owner canEdit])
        [self dragSelectionToX:[self convertPoint:e.locationInWindow fromView:nil].x];
    self.resizeSide = 0;
    if (self.owner->editor.state.audio.frames() && self.exportCandidate && !self.draggingFile)
        [self.owner select:{self.anchor, self.anchor}];
    self.panning = NO;
    self.exportCandidate = NO;
    self.selecting = NO;
    [self mouseMoved:e];
}
- (void)scrollWheel:(NSEvent *)e {
    if (!self.owner->editor.state.audio.frames() || ![self.owner canEdit])
        return;
    auto &a = self.owner->editor;
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    double dx = e.scrollingDeltaX, dy = e.scrollingDeltaY;
    if ((e.modifierFlags & NSEventModifierFlagShift) || abs(dx) > abs(dy))
        a.pan((abs(dx) > abs(dy) ? dx : dy) / [self plotWidth] * a.viewLength);
    else {
        double fraction = std::clamp((p.x - [self left]) / [self plotWidth], 0., 1.);
        double anchor = self.overview ? fraction * a.state.audio.frames()
                                      : a.viewStart + fraction * a.viewLength;
        [self.owner rememberView];
        a.zoom(pow(2, std::clamp(dy * (e.hasPreciseScrollingDeltas ? .008 : .25), -2., 2.)),
               anchor);
    }
    [self.owner refresh];
}
- (void)magnifyWithEvent:(NSEvent *)e {
    if (!self.owner->editor.state.audio.frames() || ![self.owner canEdit])
        return;
    [self.owner rememberView];
    self.owner->editor.zoom(std::max(.2, 1 + e.magnification),
                            [self frameAt:[self convertPoint:e.locationInWindow fromView:nil].x]);
    [self.owner refresh];
}
- (void)rightMouseDown:(NSEvent *)e {
    if (!self.owner->editor.state.audio.frames() || ![self.owner canEdit])
        return;
    [self.window makeFirstResponder:self];
    if ([self volumeMenu:e]) return;
    if (!self.owner->editor.state.selection.empty()) {
        [NSMenu popUpContextMenu:[self selectionMenu] withEvent:e forView:self];
        return;
    }
    Frame f = [self frameAt:[self convertPoint:e.locationInWindow fromView:nil].x];
    [self.owner playFrom:f
                   range:{f, self.owner->editor.state.audio.frames()}
                document:self.owner->editor.state.audio
                 preview:NO];
}
- (NSMenu *)selectionMenu {
    NSMenu *menu = [NSMenu new];
    for (NSArray *row in @[
             @[ (self.owner.playing || self.owner.paused) ? @"停止试听" : @"试听选区", @30 ],
             @[ @"剪切", @22 ], @[ @"复制", @23 ], @[ @"粘贴", @24 ], @[ @"删除音频选区", @26 ],
             @[ @"保留选区（裁剪）", @27 ], @[ @"淡入", @40 ], @[ @"淡出", @41 ],
             @[ @"归一化…", @42 ], @[ @"静音", @43 ], @[ @"倒放", @44 ], @[ @"反相", @45 ],
             @[ @"执行转调…", @46 ], @[ @"分路处理…", @48 ], @[ @"清除选区", @75 ]
         ]) {
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:row[0]
                                                      action:@selector(command:)
                                               keyEquivalent:@""];
        item.tag = [row[1] integerValue];
        item.target = self.owner;
        [menu addItem:item];
    }
    return menu;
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
        auto clip = exportClip(audio, range, gainDB, gainFadeMS);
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

#include "Presentation.inc"
#include "LoudnessView.inc"

static NSComboBox *keyPicker(NSRect);
// The panel view is shared by the modeless Key inspector; include order is intentional.
// clang-format off
#include "TransposePanel.inc"
#include "AudioSettings.inc"
#include "BranchWorkspace.inc"
#include "ReferenceKeyboard.inc"
#include "KeyTools.inc"
#include "KeySidebar.inc"
#include "Plugins.inc"
#include "ImportUI.inc"
// clang-format on

@implementation SKApp
- (void)rememberView {
    previousView = std::make_pair(editor.viewStart, editor.viewLength);
}
- (void)tabChanged:(id)sender {
    [self.keyPiano releaseNote];
    if (self.root.tabs.selectedSegment == 2) {
        if (!self.analysingKeys) {
            self.keyWindowField.doubleValue = editor.state.audio.keys.parameters.windowSeconds;
            self.keyMinimumField.doubleValue = editor.state.audio.keys.parameters.minimumSeconds;
        }
        [self showKeyAnalysis];
        return;
    }
    [self.root.inspectorScroll.contentView scrollToPoint:NSZeroPoint];
    [self refresh];
    [self.window makeFirstResponder:self.root.wave];
}
- (void)markerJump:(id)sender {
    NSInteger index = [sender tag];
    if (index < 0 || index >= NSInteger(editor.state.audio.markers.size()))
        return;
    self.root.selectedMarkerIndex = index;
    Frame f = editor.state.audio.markers[index].frame;
    [self select:{f, f}];
    editor.viewStart = f - editor.viewLength / 2;
    editor.clampView();
    [self refresh];
}
- (void)markerMenu:(id)sender {
    self.root.selectedMarkerIndex = [sender tag];
    NSMenu *menu = [NSMenu new];
    [menu addItem:[self item:@"改名…" key:@"" tag:76]];
    [menu addItem:[self item:@"删除" key:@"" tag:77]];
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, 24) inView:sender];
}
- (BOOL)canEdit {
    return !self.busy && !self.recording && !self.panelOpen && !self.volumeCommitPending;
}
- (void)refresh {
    // A pending gain belongs BEFORE pitch/limiting, like the committed edit. Never
    // amplify already-protected playback buffers after the limiter.
    if (liveVolume && playback.revision == editor.state.audio.revision)
        liveVolume->setPending(editor.state.selection, editor.pendingDB, editor.gainFadeMS);
    if (keyStream && !liveVolume && (self.playing || self.paused) &&
        playback.revision == editor.state.audio.revision &&
        (keyGainDB != editor.pendingDB || keyGainFadeMS != editor.gainFadeMS ||
         (editor.pendingDB && (keyGainRange.begin != editor.state.selection.begin ||
                               keyGainRange.end != editor.state.selection.end)))) {
        Frame cursor = self.playhead;
        Range range = playRange;
        bool paused = self.paused, preview = self.previewing;
        auto auditionOrigin = keyAuditionOrigin;
        [self playFrom:cursor range:range document:playback preview:preview pendingKeys:YES];
        keyAuditionOrigin = auditionOrigin;
        if (paused) {
            if (playbackFeed) playbackFeed->setPaused(true); else [self.player pause];
            self.paused = YES;
            self.playing = NO;
        }
    }
    [self updateKeyPanel];
    [self.root refresh];
    [self.window invalidateCursorRectsForView:self.root.keyLane];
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
    loudnessReading = {}; loudnessDisplayEpoch = 0;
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
    self.window.contentMinSize = NSMakeSize(1080, 700);
    self.window.releasedWhenClosed = NO;
    self.root = [[SKRoot alloc] initWithOwner:self];
    self.window.contentView = self.root;
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    self.engine = [AVAudioEngine new];
    self.player = [AVAudioPlayerNode new];
    [self.engine attachNode:self.player];
    [self buildMenu];
    [self loadPreferences];
    try {
        std::filesystem::path path;
        if (self.renderPath)
            path = std::filesystem::path(str(self.renderPath)).parent_path() / "preview-notes.md";
        else
            path = std::filesystem::path(str(NSHomeDirectory())) /
                   "Library/Application Support/WaveStudio/使用建议.md";
        notesStore = std::make_unique<Notes>(path, "0.30.1-cpp");
    } catch (const std::exception &e) {
        self.status = ns(e.what());
    }
    __weak SKApp *weak = self;
    self.timer = [NSTimer scheduledTimerWithTimeInterval:.035
                                                 repeats:YES
                                                   block:^(NSTimer *t) {
                                                       [weak tick];
                                                   }];
    [NSRunLoop.mainRunLoop addTimer:self.timer forMode:NSRunLoopCommonModes];
    self.keyMonitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                     handler:^NSEvent *(NSEvent *e) {
                                         SKApp *s = weak;
                                         if (!s || e.window != s.window || s.window.attachedSheet ||
                                             [s.window.firstResponder
                                                 isKindOfClass:NSTextView.class] ||
                                             s.busy || (s.panelOpen && !s.branchWorkspace))
                                             return e;
                                         if (e.modifierFlags & NSEventModifierFlagCommand)
                                             return e;
                                         if ([s handleTrackZoomKey:e])
                                             return nil;
                                         if (s.branchWorkspace) {
                                             NSInteger tag = e.keyCode == 49   ? 30
                                                             : e.keyCode == 53 ? 31
                                                             : e.keyCode == 43 ? 35
                                                                               : -1;
                                             if (tag < 0)
                                                 return e;
                                             if (!e.isARepeat)
                                                 [s branchTransport:tag];
                                             return nil;
                                         }
                                         return [s handleKey:e] ? nil : e;
                                     }];
    self.modifierMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskFlagsChanged
        handler:^NSEvent *(NSEvent *event) {
            SKApp *s = weak;
            if (s && s.window.isKeyWindow && !s.window.attachedSheet) {
                NSPoint p = [s.root convertPoint:s.window.mouseLocationOutsideOfEventStream fromView:nil];
                NSView *v = [s.root hitTest:p];
                if ([v respondsToSelector:@selector(automationCursor:)])
                    [(id<SKAutomationCursor>)v automationCursor:event.modifierFlags];
            }
            return event;
        }];
    self.clickMonitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:(NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown |
                                              NSEventMaskOtherMouseDown)
                                     handler:^NSEvent *(NSEvent *e) {
                                         SKApp *s = weak;
                                         if (s.branchPopover.shown && e.window != s.branchPopover.contentViewController.view.window)
                                             [s.branchPopover close];
                                         if (s && ![s dismissNotesForEvent:e])
                                             return nil;
                                         if (s && e.type == NSEventTypeLeftMouseDown &&
                                             [s canEdit] && s->editor.pendingDB &&
                                             e.window == s.window) {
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
    [NSTimer
        scheduledTimerWithTimeInterval:1
                               repeats:NO
                                 block:^(NSTimer *t) {
                                     if ([args containsObject:@"--selection-edges-checks"])
                                         [self runSelectionEdgeChecks];
                                     else if ([args containsObject:@"--track-feedback-checks"])
                                         [self runTrackFeedbackChecks];
                                     else if ([args containsObject:@"--key-target-controls-checks"])
                                         [self runKeyTargetControlChecks];
                                     else if ([args containsObject:@"--key-split-checks"])
                                         [self runKeySplitChecks];
                                     else if ([args containsObject:@"--key-definition-checks"])
                                         [self runKeyDefinitionChecks];
                                     else if ([args containsObject:@"--mode-feedback-checks"])
                                         [self runModeFeedbackChecks];
                                     else if ([args containsObject:@"--loudness-controls-checks"])
                                         [self runLoudnessControlChecks];
                                     else if ([args containsObject:@"--playback-checks"])
                                         [self runPlaybackChecks];
                                     else if ([args containsObject:@"--live-volume-checks"])
                                         [self runLiveVolumeChecks];
                                     else if ([args containsObject:@"--gain-controls-checks"])
                                         [self runGainControlChecks];
                                     else if ([args containsObject:@"--branch-feedback-checks"])
                                         [self runBranchFeedbackChecks];
                                     else if ([args containsObject:@"--live-editor-checks"])
                                         [self runBranchEditorChecks];
                                     else if ([args containsObject:@"--branch-rack-checks"])
                                         [self runBranchRackChecks];
                                     else if ([args containsObject:@"--branch-controls-checks"])
                                         [self runBranchControlChecks];
                                     else if ([args containsObject:@"--branch-workspace-checks"])
                                         [self runBranchWorkspaceChecks];
                                     else if ([args containsObject:@"--peak-protection-checks"])
                                         [self runPeakProtectionChecks];
                                     else if ([args containsObject:@"--quick-tools-checks"])
                                         [self runQuickToolsChecks];
                                     else if ([args containsObject:@"--undo-shortcut-checks"])
                                         [self runUndoShortcutChecks];
                                     else if ([args containsObject:@"--wave-scale-checks"])
                                         [self runWaveScaleChecks];
                                     else if ([args containsObject:@"--key-streaming-checks"])
                                         [self runKeyStreamingChecks];
                                     else if ([args containsObject:@"--key-feedback-checks"])
                                         [self runKeyFeedbackChecks];
                                     else if ([args containsObject:@"--import-checks"])
                                         [self runImportUIChecks];
                                     else if ([args containsObject:@"--key-workflow-checks"])
                                         [self runKeyWorkflowChecks];
                                     else if ([args containsObject:@"--feedback-checks"] ||
                                              [args containsObject:@"--plugin-checks"])
                                         [self runFeedbackChecks];
                                     else if ([args containsObject:@"--notes-checks"])
                                         [self runNotesChecks];
                                     else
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
        bool updatePlayback = (!self.previewing || keyPlaybackMode) &&
                              playback.revision == editor.state.audio.revision;
        bool restartKey = updatePlayback && keyStream && !liveVolume && (self.playing || self.paused);
        Frame cursor = self.playhead;
        Range range = playRange;
        bool paused = self.paused;
        bool preview = self.previewing;
        auto auditionOrigin = keyAuditionOrigin;
        editor.flushGain();
        if (updatePlayback) {
            playback = editor.state.audio;
            if (liveVolume)
                liveVolume->setSource(editor.state.volumeBase ? *editor.state.volumeBase : editor.state.audio,
                                      editor.state.volume, editor.state.selection, 0, editor.gainFadeMS);
        }
        if (restartKey) {
            [self playFrom:cursor
                      range:range
                   document:editor.state.audio
                    preview:preview
                pendingKeys:YES];
            keyAuditionOrigin = auditionOrigin;
            if (paused) {
                if (playbackFeed) playbackFeed->setPaused(true); else [self.player pause];
                self.paused = YES;
                self.playing = NO;
            }
        }
        self.status = @"选区音量已应用 · 边界平滑衔接";
        [self refresh];
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
    }
}
- (void)select:(Range)r {
    if (!editor.state.audio.frames() || ![self canEdit])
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
    BOOL canOverwrite = source && source->canOverwrite();
    a.informativeText = canOverwrite ? @"先写入原文件，再继续；也可以放弃本次修改。"
                                     : @"先保存为副本，再继续；也可以放弃本次修改。";
    [a addButtonWithTitle:canOverwrite ? @"写入并覆盖原文件" : @"保存为副本"];
    [a addButtonWithTitle:@"取消"];
    [a addButtonWithTitle:@"放弃修改"];
    auto result = [a runModal];
    if (result == NSAlertFirstButtonReturn) {
        self.afterSave = next;
        if (canOverwrite)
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
- (void)closeDocument:(id)sender {
    if (NSApp.keyWindow && NSApp.keyWindow != self.window) {
        [NSApp.keyWindow performClose:sender];
        return;
    }
    if (![self canEdit] || self.activeDrags || ![self saveNotes])
        return;
    [self confirmDiscard:^{
        [self clearCurrentFile];
    }];
}
- (void)clearCurrentFile {
    [self stop];
    [self.keyPiano releaseNote];
    [self.referenceEngine stop];
    ++keyGeneration;
    if (keyCancellation)
        keyCancellation->store(true);
    keyCancellation.reset();
    keyProgress.reset();
    self.analysingKeys = NO;
    selectedKeyID = 0;
    [self.keyTargetPopover close];
    [self.keyCreatePopover close];
    self.root.tabs.selectedSegment = 0;
    editor.load(Document());
    loudnessReading = {}; loudnessDisplayEpoch = 0;
    source.reset();
    previousView.reset();
    self.playhead = 0;
    self.fileName = @"未打开音频";
    self.status = @"文件已关闭 · 可继续打开或拖入音频";
    self.notesOverlay.hidden = YES;
    for (int c = 0; c < 2; ++c) {
        meter[c] = holds[c] = 0;
        clipped[c] = false;
    }
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:self.root.wave];
    [self refresh];
}
- (void)loadURL:(NSURL *)url {
    try {
        if (needsImportWorker(str(url.path))) {
            [self loadImportedURL:url];
            return;
        }
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
        return;
    }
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
            self->loudnessReading = {}; self->loudnessDisplayEpoch = 0;
            self->previousView.reset();
            for (int c = 0; c < 2; ++c) {
                self->meter[c] = 0;
                self->holds[c] = 0;
                self->clipped[c] = false;
            }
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
            [self.notesText loadMarkdown:ns(notesStore->body)];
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
    if ((![self canEdit] && !(self.branchWorkspace && self.afterSave)) || !source || !editor.state.audio.frames())
        return;
    if (!source->canOverwrite()) {
        [self saveCopy];
        return;
    }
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
- (void)copyRateChanged:(id)sender {
    const double rate = [self.outputRatePicker.selectedItem.representedObject doubleValue];
    const NSInteger previous = self.formatPicker.indexOfSelectedItem;
    std::optional<Encoding> old;
    if (previous >= 0) old = formats.at(previous);
    const BOOL preferSource = source && writableEncoding(source->encoding) &&
                              source->encoding.format.mSampleRate == rate;
    try {
        auto choices = copyFormats(editor.state.audio, rate);
        if (preferSource) choices.insert(choices.begin(), source->encoding);
        formats = std::move(choices);
    } catch (const std::exception &e) {
        if (old) [self.outputRatePicker selectItemWithTag:NSInteger(old->format.mSampleRate)];
        self.status = ns(e.what());
        [self refresh];
        return;
    }
    [self.formatPicker removeAllItems];
    NSInteger selection = preferSource ? 0 : 1; // WAV 24-bit when source encoding is unavailable.
    BOOL matched = NO;
    for (size_t i = 0; i < formats.size(); ++i) {
        const auto &f = formats[i];
        NSString *title = ns(f.label());
        if (preferSource && i == 0)
            title = [(source->canOverwrite() ? @"与源文件相同 · " : @"内部原编码 · ") stringByAppendingString:title];
        [self.formatPicker addItemWithTitle:title];
        if (!matched && old && old->container == f.container && old->format.mFormatID == f.format.mFormatID &&
            old->bits == f.bits && old->format.mFormatFlags == f.format.mFormatFlags) {
            selection = i;
            matched = YES;
        }
    }
    [self.formatPicker selectItemAtIndex:selection];
    [self formatChanged:self.formatPicker];
}
- (void)saveCopy {
    if ((![self canEdit] && !(self.branchWorkspace && self.afterSave)) || !editor.state.audio.frames())
        return;
    [self flushGain];
    [self stop];
    self.savePanel = [NSSavePanel savePanel];
    self.savePanel.title = @"保存为副本";
    self.savePanel.canCreateDirectories = YES;
    self.savePanel.allowsOtherFileTypes = NO;
    self.savePanel.extensionHidden = NO;
    self.previousExtension = @"wav";
    self.savePanel.nameFieldStringValue = [[self.fileName.stringByDeletingPathExtension
        stringByAppendingString:@"-副本"] stringByAppendingPathExtension:self.previousExtension];
    if (source)
        self.savePanel.directoryURL =
            [NSURL fileURLWithPath:ns(source->path.parent_path().string())];
    NSView *accessory = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 450, 86)];
    NSTextField *rateLabel = field(@"采样率", 12);
    rateLabel.frame = NSMakeRect(8, 52, 52, 22);
    [accessory addSubview:rateLabel];
    self.outputRatePicker = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(68, 49, 372, 28) pullsDown:NO];
    self.outputRatePicker.autoenablesItems = NO;
    const double sourceRate = editor.state.audio.rate;
    for (double rate : {sourceRate, 32000., 44100., 48000., 96000.}) {
        if ([self.outputRatePicker indexOfItemWithTag:NSInteger(rate)] >= 0) continue;
        NSString *title = [NSString stringWithFormat:@"%g kHz%@", rate/1000,
                                    rate == sourceRate ? @"（源采样率）" : @""];
        [self.outputRatePicker addItemWithTitle:title];
        self.outputRatePicker.lastItem.representedObject = @(rate);
        self.outputRatePicker.lastItem.tag = NSInteger(rate);
    }
    self.outputRatePicker.target = self;
    self.outputRatePicker.action = @selector(copyRateChanged:);
    [accessory addSubview:self.outputRatePicker];
    NSTextField *formatLabel = field(@"格式", 12);
    formatLabel.frame = NSMakeRect(8, 16, 52, 22);
    [accessory addSubview:formatLabel];
    self.formatPicker = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(68, 13, 372, 28) pullsDown:NO];
    self.formatPicker.autoenablesItems = NO;
    self.formatPicker.target = self;
    self.formatPicker.action = @selector(formatChanged:);
    [accessory addSubview:self.formatPicker];
    self.savePanel.accessoryView = accessory;
    [self copyRateChanged:self.outputRatePicker];
    if (!self.formatPicker.numberOfItems) {
        self.afterSave = nil;
        self.savePanel = nil;
        [self error:self.status];
        return;
    }
    self.panelOpen = YES;
    [self refresh];
    [self.savePanel
        beginSheetModalForWindow:self.window
               completionHandler:^(NSModalResponse result) {
                   self.panelOpen = self.branchWorkspace != nil;
                   NSURL *url = self.savePanel.URL;
                   auto encoding = self->formats.at(self.formatPicker.indexOfSelectedItem);
                   self.savePanel = nil;
                   self.formatPicker = nil;
                   self.outputRatePicker = nil;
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
                           writeCopy(d, path, encoding);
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
    if (branchAudio) branchAudio->stop();
    if (playbackFeed) playbackFeed->stop();
    playbackFeed.reset();
    branchAudio.reset();
    liveVolume.reset();
    branchLivePlayback = false;
    branchMeter.fill(0);
    auto returnCursor = keyAuditionOrigin;
    keyAuditionOrigin.reset();
    if (keyPlaybackCancellation)
        keyPlaybackCancellation->store(true);
    keyPlaybackCancellation.reset();
    keyStream.reset();
    keyRenderPending = keyPlaybackStarted = keyPlaybackMode = playbackDrained = false;
    keyPlaybackMeters.clear();
    keyMeterFrames = 0;
    BOOL wasPreviewing = self.previewing;
    ++generation;
    [self.player stop];
    [self.engine stop];
    self.playing = NO;
    self.paused = NO;
    self.previewing = NO;
    if (wasPreviewing && self.pitchPanel) {
        self.pitchPreview.title = @"试听 5 秒";
        self.pitchStatus.stringValue = @"试听已停止 · 尚未应用，可调整后再次试听。";
    }
    outstanding = 0;
    self.playhead = returnCursor.value_or(editor.state.selection.begin);
    meter[0] = meter[1] = 0;
}
- (void)playFrom:(Frame)start range:(Range)range document:(Document)document preview:(BOOL)preview {
    [self playFrom:start
              range:range
           document:std::move(document)
            preview:preview
        pendingKeys:!preview];
}
- (void)playFrom:(Frame)start
           range:(Range)range
        document:(Document)document
         preview:(BOOL)preview
     pendingKeys:(BOOL)pendingKeys {
    [self beginPlayback:start
                  range:range
               document:std::move(document)
                preview:preview
            pendingKeys:pendingKeys];
}
- (void)beginPlayback:(Frame)start
                range:(Range)range
             document:(Document)document
              preview:(BOOL)preview
          pendingKeys:(BOOL)pendingKeys {
    if ((![self canEdit] && !(preview && (self.pitchPanel || self.branchWorkspace) && !self.busy &&
                              !self.recording)) ||
        range.empty() || start >= range.end)
        return;
    [self stop];
    loudnessReading = {}; loudnessDisplayEpoch = 0;
    playback = std::move(document);
    keyPlaybackMode = pendingKeys;
    if ((!preview || pendingKeys) && playback.revision == editor.state.audio.revision) {
        liveVolume = std::make_shared<LiveVolume>(
            editor.state.volumeBase ? *editor.state.volumeBase : editor.state.audio,
            editor.state.volume, editor.state.selection, editor.pendingDB, editor.gainFadeMS);
        liveVolume->seek(start);
    }
    try {
        if (pendingKeys) {
            auto plan = pendingKeyPlan(playback);
            if (std::any_of(plan.begin(), plan.end(), [](auto &op) { return op.semitones != 0; })) {
                keyGainRange = editor.state.selection;
                keyGainDB = playback.revision == editor.state.audio.revision ? editor.pendingDB : 0;
                keyGainFadeMS = editor.gainFadeMS;
                auto reader = liveVolume;
                keyStream = std::make_shared<PitchStream>(
                    playback, plan, keyGainRange, reader ? 0 : keyGainDB, keyGainFadeMS,
                    reader ? std::function<std::vector<float>(Range)>([reader](Range r) { return reader->read(r); })
                           : std::function<std::vector<float>(Range)>{});
                keyPlaybackCancellation = std::make_shared<std::atomic<bool>>(false);
            }
        }
    } catch (const std::exception &e) {
        [self stop];
        [self error:ns(e.what())];
        return;
    }
#ifdef SK_UI_CHECKS
    keyScheduledSamples.clear();
    volumeScheduledSamples.clear();
    keyRenderedOffMain = false;
#endif
    playRange = range;
    scheduled = std::max(range.begin, start);
    origin = scheduled;
    lastMeterElapsed = 0;
    self.playhead = scheduled;
    self.previewing = preview;
    branchLivePlayback = preview && self.branchWorkspace;
    AVAudioFormat *format =
        [[AVAudioFormat alloc] initStandardFormatWithSampleRate:playback.rate
                                                       channels:playback.channels];
    [self.engine disconnectNodeOutput:self.player];
    [self.engine connect:self.player to:self.engine.mainMixerNode format:format];
    try {
        [self configureOutput:outputRoute];
    } catch (const std::exception &e) {
        [self stop];
        [self error:ns(e.what())];
        return;
    }
    NSError *error = nil;
    if (![self.engine startAndReturnError:&error]) {
        [self error:error.localizedDescription];
        return;
    }
    self.player.volume = self.muted ? 0 : self.volume;
    self.paused = branchLivePlayback && branchStartPaused;
    self.playing = !self.paused;
    [self fillPlayback];
    if (keyStream)
        self.status = @"实时预听移调 · 音频尚未修改";
    [self.root refreshTransport];
}
#include "KeyPlayback.inc"
- (void)fillPlayback {
    if (playbackFeed) return;
    if (!keyPlaybackCancellation)
        keyPlaybackCancellation = std::make_shared<std::atomic<bool>>(false);
    auto cancel = keyPlaybackCancellation;
    PlaybackFeed::Reader read;
    auto volumeReader = liveVolume;
    if (keyStream) {
        auto stream = keyStream;
        read = [stream, cancel](Range r, std::array<float, 3> &) {
            return stream->render(r, [cancel] { return cancel->load(); });
        };
    } else if (branchLivePlayback) {
        branchAudio = std::make_shared<BranchPlayback>(parallelSource, parallelRange, branchTracksAudio, branchGraph, cancel, branchBases);
        auto branch = branchAudio;
        read = [branch](Range r, std::array<float, 3> &peaks) { return branch->read(r, peaks); };
    } else if (volumeReader) {
        read = [volumeReader](Range r, std::array<float, 3> &) { return volumeReader->read(r); };
    } else {
        auto document = playback;
        read = [document](Range r, std::array<float, 3> &) { return document.samples(r); };
    }
    playbackFeed = std::make_shared<PlaybackFeed>(self.player, playback.rate, playback.channels,
        playRange, scheduled, self.loop && !self.previewing, keyStream != nullptr,
        std::move(read), volumeReader ? std::function<void(Frame)>([volumeReader](Frame f) { volumeReader->seek(f); })
                                     : std::function<void(Frame)>{}, cancel);
    if (branchLivePlayback && branchStartPaused) playbackFeed->setPaused(true);
    playbackFeed->start(keyStream != nullptr || branchLivePlayback);
    [self syncPlaybackStatus];
}
- (void)tick {
    [self syncPlaybackStatus];
    if (self.importing && importProgress) {
        double progress = importProgress->load();
        self.status = importCancellation && importCancellation->load()
                          ? @"正在取消导入…"
                          : [NSString stringWithFormat:@"正在导入音频… %.0f%%", progress * 100];
        self.root.statusLabel.stringValue = self.status;
        self.root.busyOverlay.importBar.doubleValue = progress * 100;
        self.root.busyOverlay.needsDisplay = YES;
    }
    [self updateReferenceAudio];
    [self updateKeyPanel];
    if (++routeCheckTicks >= 30) {
        routeCheckTicks = 0;
        if (self.playing && (!deviceAvailable(activeOutput) ||
                             (outputRoute.uid.empty() && defaultDevice(false) != activeOutput))) {
            [self stop];
            self.status = @"输出设备已断开或默认设备已改变；请确认设置后重新播放。";
            [self refresh];
        }
        if (self.recording && capture && !deviceAvailable(capture->device())) {
            [self record];
            return;
        }
    }
    if (self.playing) {
        AVAudioTime *node = self.player.lastRenderTime;
        AVAudioTime *time = node ? [self.player playerTimeForNodeTime:node] : nil;
        if (time && time.sampleTime >= 0) {
            Frame elapsed = time.sampleTime;
            if ((!self.loop || self.previewing) && playbackDrained) {
                [self stop];
                self.status = @"播放结束";
                [self refresh];
                return;
            }
            self.playhead =
                (self.loop && !self.previewing)
                    ? playRange.begin + (origin - playRange.begin + elapsed) % playRange.size()
                    : std::min(playRange.end, origin + elapsed);
            if (self.follow && !self.previewing && !self.root.wave.resizeSide &&
                (self.playhead < editor.viewStart ||
                 self.playhead > editor.viewStart + editor.viewLength * .92)) {
                editor.viewStart = self.playhead - editor.viewLength * .15;
                editor.clampView();
                self.root.overview.needsDisplay = YES;
                self.root.keyLane.needsDisplay = YES;
            }
            std::vector<Range> ranges;
            if (self.loop && !self.previewing && elapsed - lastMeterElapsed >= playRange.size())
                ranges.push_back(playRange);
            else if (self.loop && !self.previewing) {
                Frame before = playRange.begin +
                               (origin - playRange.begin + lastMeterElapsed) % playRange.size();
                if (self.playhead < before) {
                    ranges.push_back({before, playRange.end});
                    ranges.push_back({playRange.begin, self.playhead});
                } else
                    ranges.push_back({before, self.playhead});
            } else
                ranges.push_back(
                    {std::min(playRange.end, origin + lastMeterElapsed), self.playhead});
            std::array<float, 3> trackPeaks{};
            while (keyPlaybackMeters.size() > 1 && keyPlaybackMeters[1].begin <= elapsed) {
                for (int t = 0; t < 3; ++t)
                    trackPeaks[t] = std::max(trackPeaks[t], keyPlaybackMeters.front().tracks[t]);
                keyPlaybackMeters.pop_front();
            }
            if (!keyPlaybackMeters.empty() && keyPlaybackMeters.front().loudness.epoch >= loudnessDisplayEpoch)
                loudnessReading = keyPlaybackMeters.front().loudness;
            if (branchLivePlayback && !keyPlaybackMeters.empty())
                for (int t = 0; t < 3; ++t)
                    branchMeter[t] = std::max({trackPeaks[t], keyPlaybackMeters.front().tracks[t],
                                              branchMeter[t] * .72f});
            for (int c = 0; c < 2; ++c) {
                float value = 0;
                if ((keyStream || branchLivePlayback || liveVolume) && !keyPlaybackMeters.empty())
                    value = keyPlaybackMeters.front().peaks[c];
                else if (c < playback.channels)
                    for (auto r : ranges) {
                        if (r.empty())
                            continue;
                        if ((!self.previewing || keyPlaybackMode) && editor.pendingDB != 0) {
                            auto values = playback.samples(r);
                            for (Frame f = r.begin; f < r.end; ++f)
                                value = std::max(
                                    value,
                                    std::abs(values[size_t(f - r.begin) * playback.channels + c] *
                                             gainMultiplier(f, editor.state.selection,
                                                            editor.pendingDB, playback.rate,
                                                            editor.gainFadeMS)));
                        } else {
                            auto p = playback.peak(r, c);
                            value = std::max({value, std::abs(p.low), std::abs(p.high)});
                        }
                    }
                meter[c] = std::max(value, meter[c] * .72f);
                holds[c] = std::max(holds[c], value);
                clipped[c] |= value >= 1;
            }
            lastMeterElapsed = elapsed;
        }
    } else if (self.recording) {
        if (capture->error()) {
            [self record];
            return;
        }
        for (int c = 0; c < 2; ++c) {
            meter[c] = c == 1 && capture->channels() == 1 ? meter[0] : capture->peak(c);
            holds[c] = std::max(holds[c], meter[c]);
            clipped[c] |= meter[c] >= 1;
        }
    }
    [self refreshParallelMeters];
    [self.root refreshTransport];
}
- (void)record {
    if (self.recording) {
        self.recording = NO;
        auto recorder = std::move(capture);
        NSURL *url = self.recordingURL;
        self.recordingURL = nil;
        auto next = std::make_shared<Editor>(editor);
        bool newFile = !source && !editor.state.audio.frames();
        [self perform:@"正在整理录音…"
            task:[next, url, recorder, newFile] {
                try {
                    recorder->finish();
                    auto recorded = readAudio(str(url.path));
                    if (!recorded.frames())
                        throw std::runtime_error("没有录到音频。");
                    if (recorded.rate != next->state.audio.rate)
                        throw std::runtime_error("录音采样率不匹配。");
                    if (newFile)
                        next->commit(recorded, {0, recorded.frames()}, "录音");
                    else {
                        recorded = matchRecordingChannels(recorded, next->state.audio.channels);
                        auto r = next->state.selection;
                        next->commit(next->state.audio.replace(r, recorded.pieces),
                                     {r.begin, r.begin + recorded.frames()}, "录音");
                    }
                } catch (const std::exception &e) {
                    throw std::runtime_error(std::string(e.what()) + "\n原始录音保留在 " +
                                             str(url.path));
                }
            }
            completion:^{
                self->editor = std::move(*next);
                [[NSFileManager defaultManager] removeItemAtURL:url error:nil];
                self.playhead = self->editor.state.selection.begin;
                self.status = @"录音完成 · 可撤销";
            }];
        return;
    }
    if (![self canEdit] || self.requestingRecordingPermission)
        return;
    auto permission = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
    if (permission == AVAuthorizationStatusNotDetermined) {
        self.requestingRecordingPermission = YES;
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                 completionHandler:^(BOOL granted) {
                                     dispatch_async(dispatch_get_main_queue(), ^{
                                         self.requestingRecordingPermission = NO;
                                         self.status = granted
                                                           ? @"麦克风权限已允许，请再点录音开始。"
                                                           : @"麦克风权限未允许。";
                                         [self refresh];
                                     });
                                 }];
        return;
    }
    if (permission != AVAuthorizationStatusAuthorized) {
        [self error:@"请在 macOS 系统设置 → 隐私与安全性 → 麦克风中允许声刻录音。"];
        return;
    }
    [self flushGain];
    [self stop];
    self.recordingURL =
        [NSURL fileURLWithPath:[NSTemporaryDirectory()
                                   stringByAppendingPathComponent:
                                       [NSString stringWithFormat:@"Shengke-recording-%@.wav",
                                                                  NSUUID.UUID.UUIDString]]];
    try {
        capture = std::make_shared<InputRecorder>(
            str(self.recordingURL.path), editor.state.audio.rate, resolveRoute(inputRoute, true));
        capture->start();
    } catch (const std::exception &e) {
        capture.reset();
        [[NSFileManager defaultManager] removeItemAtURL:self.recordingURL error:nil];
        self.recordingURL = nil;
        [self error:ns(e.what())];
        return;
    }
    self.recording = YES;
    self.status = @"录音中 · 点击录音按钮结束";
    [self refresh];
}
- (void)selectionChanged:(NSTextField *)field {
    if (!editor.state.audio.frames() || ![self canEdit] || self.applyingSelection)
        return;
    self.applyingSelection = YES;
    try {
        NSMutableArray<NSString *> *values = [NSMutableArray array];
        for (NSTextField *f in self.root.timeFields)
            [values addObject:[(f.currentEditor ? f.currentEditor.string : f.stringValue) copy]];
        BOOL samples = self.root.units.selectedSegment == 1;
        Frame start = parseTime(str(values[0]), editor.state.audio.rate, samples);
        Frame end = field.tag == 2
                        ? start + parseTime(str(values[2]), editor.state.audio.rate, samples)
                        : parseTime(str(values[1]), editor.state.audio.rate, samples);
        editor.state.audio.check({start, end});
        [self.window makeFirstResponder:self.root.wave];
        [self select:{start, end}];
    } catch (const std::exception &e) {
        [self error:ns(e.what())];
    }
    self.applyingSelection = NO;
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
    if (!self.notesOverlay) {
        NSView *v = [[NSView alloc]
            initWithFrame:NSMakeRect(self.root.bounds.size.width - 628, 82, 610, 450)];
        v.wantsLayer = YES;
        v.layer.backgroundColor = NSColor.windowBackgroundColor.CGColor;
        v.layer.cornerRadius = 12;
        v.layer.borderWidth = 1;
        v.layer.borderColor = color(1, 1, 1, .18).CGColor;
        v.autoresizingMask = NSViewMinXMargin | NSViewMaxYMargin;
        self.notesOverlay = v;
        NSTextField *title = field(@"使用建议 · v0.30.1", 17);
        title.font = [NSFont systemFontOfSize:17 weight:NSFontWeightSemibold];
        title.frame = NSMakeRect(16, 412, 578, 24);
        [v addSubview:title];
        NSTextField *hint =
            field(@"可粘贴图片和文字，关闭即保存；升级保留。拖入 .md 可追加建议。", 12);
        hint.textColor = NSColor.secondaryLabelColor;
        hint.frame = NSMakeRect(16, 380, 578, 20);
        [v addSubview:hint];
        NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(16, 52, 578, 316)];
        scroll.hasVerticalScroller = YES;
        scroll.borderType = NSBezelBorder;
        self.notesText = [[SKNotesView alloc] initWithFrame:NSMakeRect(0, 0, 578, 316)];
        ((SKNotesView *)self.notesText).owner = self;
        [self.notesText registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
        self.notesText.richText = YES;
        self.notesText.importsGraphics = YES;
        self.notesText.assetsDirectory =
            [NSURL fileURLWithPath:ns((notesStore->path.parent_path() / "使用建议附件").string())
                       isDirectory:YES];
        self.notesText.editable = YES;
        self.notesText.selectable = YES;
        self.notesText.allowsUndo = YES;
        self.notesText.automaticQuoteSubstitutionEnabled = NO;
        self.notesText.automaticDashSubstitutionEnabled = NO;
        self.notesText.font = [NSFont systemFontOfSize:14];
        self.notesText.textContainerInset = NSMakeSize(12, 12);
        self.notesText.verticallyResizable = YES;
        self.notesText.horizontallyResizable = NO;
        self.notesText.autoresizingMask = NSViewWidthSizable;
        self.notesText.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
        self.notesText.textContainer.widthTracksTextView = YES;
        self.notesText.delegate = self;
        [self.notesText setAccessibilityLabel:@"使用建议正文"];
        scroll.documentView = self.notesText;
        [v addSubview:scroll];
        self.notesStatus = field(@"已保存 · v0.30.1", 11);
        self.notesStatus.textColor = NSColor.secondaryLabelColor;
        self.notesStatus.frame = NSMakeRect(16, 16, 470, 20);
        [v addSubview:self.notesStatus];
        NSButton *close = button(self, @"关闭", 71);
        close.frame = NSMakeRect(516, 12, 78, 28);
        [v addSubview:close];
        [self.root addSubview:v];
    }
    [self.notesText loadMarkdown:ns(notesStore->body)];
    self.notesOverlay.hidden = NO;
    [self.window makeFirstResponder:self.notesText];
}
- (BOOL)saveNotes {
    if (!notesStore || !self.notesText)
        return YES;
    try {
        notesStore->save(str([self.notesText markdown]));
        self.notesStatus.stringValue = @"已保存 · 升级保留全文";
        return YES;
    } catch (const std::exception &e) {
        self.notesStatus.stringValue = ns(e.what());
        return NO;
    }
}
- (BOOL)dismissNotesForEvent:(NSEvent *)event {
    if (!self.notesOverlay || self.notesOverlay.hidden)
        return YES;
    if (event && event.window == self.window) {
        NSPoint point = [self.notesOverlay convertPoint:event.locationInWindow fromView:nil];
        if (NSPointInRect(point, self.notesOverlay.bounds))
            return YES;
        // The ! button already toggles the panel. Do not close then reopen it on the same click.
        point = [self.root.notes convertPoint:event.locationInWindow fromView:nil];
        if (NSPointInRect(point, self.root.notes.bounds))
            return YES;
    }
    if (![self saveNotes])
        return NO;
    self.notesOverlay.hidden = YES;
    if (self.window.firstResponder == self.notesText)
        [self.window makeFirstResponder:self.root.wave];
    return YES;
}
- (void)textDidChange:(NSNotification *)note {
    [self saveNotes];
}
- (void)command:(id)sender {
    NSInteger tag = [sender isKindOfClass:NSNumber.class] ? [sender integerValue] : [sender tag];
    if (self.branchWorkspace) {
        if (tag == 30 || tag == 31 || tag == 35 || tag == 37) {
            [self branchTransport:tag];
            return;
        }
        if (tag == 14 || tag == 15 || tag == 16) {
            if (!self.branchBusy && !self.branchApplying) {
                self.branchSaveTag = tag;
                [self applyBranchMix];
            }
            return;
        }
    }
    if (tag == 80) {
        self.muted = !self.muted;
        self.player.volume = self.muted ? 0 : self.volume;
        [self.root refreshTransport];
        [self.window makeFirstResponder:self.root.wave];
        return;
    }
    if (tag == 81) {
        for (int c = 0; c < 2; ++c) {
            holds[c] = 0;
            clipped[c] = false;
        }
        [self.root refreshTransport];
        [self.window makeFirstResponder:self.root.wave];
        return;
    }
    if (tag == 78) {
        [self selectionChanged:self.root.timeFields[0]];
        return;
    }
    if (tag == 61) {
        [self showWorkflow];
        return;
    }
    if (tag == 70) {
        if (self.notesOverlay && !self.notesOverlay.hidden) {
            [self command:@71];
            return;
        }
        [self showNotes];
        return;
    }
    if (tag == 71) {
        if ([self saveNotes]) {
            self.notesOverlay.hidden = YES;
            [self refresh];
            [self.window makeFirstResponder:self.root.wave];
        }
        return;
    }
    if (tag == 1) {
        [NSApp orderFrontStandardAboutPanelWithOptions:@{
            NSAboutPanelOptionApplicationName : @"声刻 C++",
            NSAboutPanelOptionApplicationVersion : @"0.30.1 开发预览"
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
    if (![self canEdit] && !(self.volumeCommitPending && (self.playing || self.paused) &&
                            (tag == 30 || tag == 31 || tag == 35)))
        return;
    try {
        switch (tag) {
        case 12: {
            [self confirmDiscard:^{
                NSOpenPanel *p = [NSOpenPanel openPanel];
                p.allowedContentTypes = @[
                    UTTypeAudio,
                    [UTType typeWithIdentifier:@"local.shengke.encrypted-audio"] ?: UTTypeData
                ];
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
        case 21:
            [self stop];
            if (tag == 20)
                editor.undo();
            else
                editor.redo();
            [self restoreKeySelectionAfterHistory];
            self.playhead = editor.state.selection.begin;
            if (self.window.firstResponder == self.root.keyLane) {
                [self refresh];
                return;
            }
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
            if (self.window.firstResponder == self.root.keyLane) {
                if (selectedKeyID) {
                    targetKeyID = selectedKeyID;
                    [self deleteSelectedKeyRegion:nil];
                }
                return;
            }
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
                if (playbackFeed) playbackFeed->setPaused(true); else [self.player pause];
                self.playing = NO;
                self.paused = YES;
            } else if (self.paused) {
                if (playbackFeed) playbackFeed->setPaused(false);
                else [self.player play];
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
            bool pendingKeys = keyPlaybackMode;
            auto auditionOrigin = keyAuditionOrigin;
            self.loop = !self.loop;
            if (active) {
                [self playFrom:p range:range document:doc preview:preview pendingKeys:pendingKeys];
                keyAuditionOrigin = auditionOrigin;
                if (wasPaused) {
                    if (playbackFeed) playbackFeed->setPaused(true); else [self.player pause];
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
            NSInteger i = self.root.selectedMarkerIndex;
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
        case 62:
            [self showAudioSettings];
            return;
        case 46:
            [self showTranspose];
            return;
        case 48:
            [self showParallel];
            return;
        case 47:
            [self showKeyAnalysis];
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
            [self rememberView];
            editor.zoom(2, editor.state.selection.begin);
            break;
        case 51:
            [self rememberView];
            editor.zoom(.5, editor.state.selection.begin);
            break;
        case 52:
            [self rememberView];
            editor.fit();
            break;
        case 53:
            [self rememberView];
            if (!editor.state.selection.empty()) {
                editor.viewStart = editor.state.selection.begin;
                editor.viewLength = editor.state.selection.size();
                editor.clampView();
            }
            break;
        case 54:
            if (previousView) {
                auto old = *previousView;
                [self rememberView];
                editor.viewStart = old.first;
                editor.viewLength = old.second;
                editor.clampView();
            }
            break;
        case 60: {
            NSAlert *a = [NSAlert new];
            a.messageText = @"声刻 C++ 快捷操作";
            a.informativeText =
                @"空格播放/停止；P "
                @"或逗号暂停；Shift＋空格从光标播放到末尾。\n滚轮围绕指针缩放，Shift＋滚轮平移。\n"
                @"选区上方旋钮调音量，旁边输入过渡毫秒数，点击别处提交。\n设置菜单可选声卡和 "
                @"I/O。\n选区拖出 WAV 48k/24-bit/立体声，首尾 15 ms "
                @"淡化。\nDelete 删除自动衔接，删开头自动淡入。\n⌘S 覆盖；⇧⌘S 可选格式副本。\nM "
                @"添加标记；D 淡入；G/H 横向放大/缩小；R/T 缩小/放大；Q/W "
                @"显示选区两端，E 恢复上一视图。\n工具 → "
                @"识别调性（Key）：调整秒数后应用，点击区间确认。"
                @"\n工具 → 执行转调：选区/整曲、目标 Key 或半音，试听后执行。"
                @"\n工具 → 分路处理：A 原声 / B、C 效果轨，Solo、Mute 与多点自动化，试听后应用。"
                @"\n插件菜单查看本机 AU/VST 清单；分路 B、C 轨可插入 "
                @"AU/VST3。\n工作流菜单已预留入口。右上角 ! 记录使用建议。";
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
- (BOOL)handleTrackZoomKey:(NSEvent *)event {
    if (event.modifierFlags & (NSEventModifierFlagShift | NSEventModifierFlagControl |
                               NSEventModifierFlagOption | NSEventModifierFlagCommand))
        return NO;
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    BOOL zoomIn = [key isEqualToString:@"g"];
    if (!zoomIn && ![key isEqualToString:@"h"])
        return NO;
    if (!editor.state.audio.frames() || self.recording || self.branchApplying)
        return NO;
    double factor = zoomIn ? 2. : .5;
    NSPoint mouse = self.window.mouseLocationOutsideOfEventStream;
    if (self.branchWorkspace) {
        if (self.branchBusy) return NO;
        double anchor = branchCursor;
        if (anchor < branchViewStart || anchor > branchViewStart + branchViewLength)
            anchor = branchViewStart + branchViewLength / 2;
        for (SKBranchTrack *row in self.branchTracks) {
            NSPoint p = [row.canvas convertPoint:mouse fromView:nil];
            if (NSPointInRect(p, row.canvas.visibleRect) && p.x >= 8 && p.x <= row.canvas.bounds.size.width - 8) {
                anchor = [row.canvas frameAt:p.x];
                break;
            }
        }
        [self zoomBranchBy:factor anchor:anchor];
    } else {
        SKWave *wave = self.root.wave;
        NSPoint p = [wave convertPoint:mouse fromView:nil];
        double anchor = self.playhead;
        if (NSPointInRect(p, wave.visibleRect) && p.x >= [wave left] && p.x <= NSMaxX(wave.bounds) - 12)
            anchor = [wave frameAt:p.x];
        else if (anchor < editor.viewStart || anchor > editor.viewStart + editor.viewLength)
            anchor = editor.viewStart + editor.viewLength / 2;
        [self rememberView];
        editor.zoom(factor, anchor);
        [self refresh];
    }
    return YES;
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
    if ([k isEqualToString:@"e"] && previousView) {
        auto old = *previousView;
        [self rememberView];
        editor.viewStart = old.first;
        editor.viewLength = old.second;
        editor.clampView();
        [self refresh];
        return YES;
    }
    NSDictionary *keys = @{
        @"p" : @35,
        @"," : @35,
        @"x" : @36,
        @"3" : @32,
        @"4" : @33,
        @"m" : @34,
        @"d" : @40,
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
    NSMenuItem *close = [[NSMenuItem alloc] initWithTitle:@"关闭文件"
                                                   action:@selector(closeDocument:)
                                            keyEquivalent:@"w"];
    close.target = self;
    close.tag = 17;
    [file addItem:close];
    NSMenu *edit = menu(@"编辑");
    for (NSArray *p in @[
             @[ @"撤销", @"z", @20 ], @[ @"重做", @"z", @21 ], @[ @"剪切", @"x", @22 ],
             @[ @"复制", @"c", @23 ], @[ @"粘贴", @"v", @24 ], @[ @"全选", @"a", @25 ],
             @[ @"删除选区", @"", @26 ], @[ @"裁剪至选区", @"t", @27 ], @[ @"插入静音…", @"", @28 ]
         ]) {
        NSMenuItem *i = [self item:p[0] key:p[1] tag:[p[2] integerValue]];
        if (i.tag == 21) {
            i.keyEquivalent = @"Z";
            i.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
        }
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
    NSMenu *tools = menu(@"工具");
    for (NSDictionary *tool in quickToolCatalog())
        [tools addItem:[self item:tool[@"title"] key:@"" tag:[tool[@"id"] integerValue]]];
    [menu(@"设置") addItem:[self item:@"音频设备与 I/O…" key:@"," tag:62]];
    self.pluginsMenu = menu(@"插件");
    [self refreshPlugins:nil];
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
             @[ @"恢复上次视图", @54 ], @[ @"最大化 / 还原窗口", @55 ]
         ])
        [view addItem:[self item:p[0]
                             key:[p[1] integerValue] == 52 ? @"0" : @""
                             tag:[p[1] integerValue]]];
    [menu(@"帮助") addItem:[self item:@"使用说明" key:@"" tag:60]];
    NSApp.mainMenu = bar;
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    if (item.action == @selector(masterInsertAction:) || item.action == @selector(branchInsert:) ||
        item.action == @selector(branchLoadPreset:))
        return self.branchWorkspace && !self.branchBusy && !self.branchApplying;
    if (item.tag == 15)
        item.title = source && !source->canOverwrite() ? @"保存为副本…" : @"写入并覆盖原文件";
    if (item.action == @selector(showPluginList:))
        return YES;
    if (self.branchWorkspace) {
        if (item.tag == 30 || item.tag == 31)
            return YES;
        if (item.tag == 35 || item.tag == 37)
            return !self.branchBusy;
        if (item.tag == 14 || item.tag == 15 || item.tag == 16)
            return !self.branchBusy && (item.tag == 16 || bool(source));
    }
    if (item.tag == 17)
        return (NSApp.keyWindow && NSApp.keyWindow != self.window) ||
               ([self canEdit] && !self.activeDrags && (source || editor.state.audio.frames()));
    if (self.volumeCommitPending && (self.playing || self.paused) &&
        (item.tag == 30 || item.tag == 31 || item.tag == 35)) return YES;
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
    case 46:
    case 47:
    case 48:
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
- (void)windowDidResignKey:(NSNotification *)notification {
    if (notification.object == self.window)
        [self.keyPiano releaseNote];
}
- (void)windowWillClose:(NSNotification *)notification {
    if (notification.object == self.window)
        [self.keyPiano releaseNote];
}
- (void)applicationDidResignActive:(NSNotification *)notification {
    [self.keyPiano releaseNote];
    [self dismissNotesForEvent:nil];
    [self.branchPopover close];
}
- (BOOL)windowShouldClose:(NSWindow *)window {
    if (window != self.window)
        return YES;
    if (self.busy || self.volumeCommitPending || self.recording || self.panelOpen || self.activeDrags) {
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
    if (self.branchWorkspace) {
        if (branchQuitPrompt || self.afterSave || self.busy || self.window.attachedSheet)
            return NSTerminateCancel;
        if (![self saveNotes]) {
            [self error:@"使用建议未能保存。"];
            return NSTerminateCancel;
        }
        [self stopParallel:nil];
        if (!editor.dirty()) {
            [self cancelParallel:nil];
            return NSTerminateNow;
        }
        branchQuitPrompt = true;
        [self confirmDiscard:^{
            [self cancelParallel:nil];
            self.allowQuit = YES;
            dispatch_async(dispatch_get_main_queue(), ^{ [NSApp terminate:nil]; });
        }];
        branchQuitPrompt = false;
        return NSTerminateCancel;
    }
    if (self.busy || self.volumeCommitPending || self.recording || self.panelOpen || self.activeDrags) {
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
    [self cancelKeyCreationAnalysis];
    source.reset();
    [self.timer invalidate];
    [self.keyPiano releaseNote];
    [self.referenceEngine stop];
    [self stop];
    if (parallelCancellation) parallelCancellation->store(true);
    branchTracksAudio = {};
    for (auto &entry : branchEditors) entry.second.link->discard();
    branchEditors.clear();
    finishPluginJobs();
    if (self.keyMonitor)
        [NSEvent removeMonitor:self.keyMonitor];
    if (self.modifierMonitor)
        [NSEvent removeMonitor:self.modifierMonitor];
    if (self.clickMonitor)
        [NSEvent removeMonitor:self.clickMonitor];
}
@end

#ifdef SK_UI_CHECKS
#include "BranchControlChecks.inc"
#include "BranchRackChecks.inc"
#include "BranchEditorChecks.inc"
#include "GainControlChecks.inc"
#include "LoudnessControlChecks.inc"
#include "PlaybackChecks.inc"
#include "LiveVolumeChecks.inc"
#include "BranchUIChecks.inc"
#include "FeedbackChecks.inc"
#include "ImportUIChecks.inc"
#include "KeyDefinitionChecks.inc"
#include "KeyFeedbackChecks.inc"
#include "KeyStreamingChecks.inc"
#include "KeyWorkflowChecks.inc"
#include "ModeFeedbackChecks.inc"
#include "NotesChecks.inc"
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
