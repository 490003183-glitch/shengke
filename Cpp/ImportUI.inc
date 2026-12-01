// Only the successful child result replaces the current document.
@implementation SKApp (Import)
- (void)cancelMusicImport:(id)sender {
    if (importCancellation)
        importCancellation->store(true);
    self.root.busyOverlay.cancelImport.enabled = NO;
    self.status = @"正在取消导入…";
}
- (void)loadImportedURL:(NSURL *)url {
    [self stop];
    [self.keyPiano releaseNote];
    self.busy = YES;
    self.importing = YES;
    self.status = @"正在导入音频 · 0%";
    auto cancelled = importCancellation = std::make_shared<std::atomic_bool>(false);
    auto progress = importProgress = std::make_shared<std::atomic<double>>(0);
    auto path = std::filesystem::path(str(url.path));
    auto worker = std::filesystem::canonical(str(NSProcessInfo.processInfo.arguments.firstObject))
                      .parent_path() /
                  "ShengkeImport";
    auto temporaryRoot =
        self.renderPath
            ? std::filesystem::path(str(self.renderPath.stringByDeletingLastPathComponent)) /
                  "imports"
            : std::filesystem::path(str(NSTemporaryDirectory())) / "ShengkeImports";
    [self refresh];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        auto result = std::make_shared<std::optional<ImportedAudio>>();
        NSString *failure = nil;
        BOOL wasCancelled = NO;
        try {
            result->emplace(importInWorker(
                path, worker, temporaryRoot, [progress](double p) { progress->store(p); },
                [cancelled] { return cancelled->load(); }));
        } catch (const ImportCancelled &) {
            wasCancelled = YES;
        } catch (const std::exception &e) {
            failure = ns(e.what());
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self.busy = NO;
            self.importing = NO;
            self->importCancellation.reset();
            self->importProgress.reset();
            if (wasCancelled || cancelled->load()) {
                self.status = @"导入已取消 · 原编辑内容已保留";
            } else if (failure) {
                self.status = @"导入失败 · 原编辑内容已保留";
            } else {
                ++self->keyGeneration;
                if (self->keyCancellation)
                    self->keyCancellation->store(true);
                self->keyCancellation.reset();
                self->keyProgress.reset();
                self.analysingKeys = NO;
                self->selectedKeyID = 0;
                [self.keyTargetPopover close];
                self->editor.load((*result)->audio);
                self->loudnessReading = {}; self->loudnessDisplayEpoch = 0;
                self->source = std::move((*result)->source);
                self->previousView.reset();
                for (int c = 0; c < 2; ++c) {
                    self->meter[c] = self->holds[c] = 0;
                    self->clipped[c] = false;
                }
                self.fileName = url.lastPathComponent;
                self.playhead = 0;
                self.status = @"已导入 · 保存时请选择副本或 WAV";
                [[NSDocumentController sharedDocumentController] noteNewRecentDocumentURL:url];
                [self.window makeFirstResponder:self.root.wave];
            }
            result->reset();
            [self refresh];
            if (failure && !cancelled->load())
                [self error:failure];
        });
    });
}
@end
