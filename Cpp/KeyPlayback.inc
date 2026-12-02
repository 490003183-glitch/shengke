// UI telemetry only. Buffer replenishment never dispatches through the main queue.
- (void)syncPlaybackStatus {
    if (!playbackFeed) return;
    auto status = playbackFeed->takeStatus();
    if (!status.error.empty()) {
        [self stop];
        self.status = ns(status.error);
        if (self.branchWorkspace) self.parallelStatus.stringValue = self.status;
        [self refresh];
        return;
    }
    scheduled = status.scheduled;
    outstanding = status.outstanding;
    keyPlaybackStarted = status.started;
    playbackDrained = status.finished;
    keyRenderPending = !status.started;
    for (const auto &entry : status.meters) keyPlaybackMeters.push_back(entry);
    while (keyPlaybackMeters.size() > 512) keyPlaybackMeters.pop_front();
#ifdef SK_UI_CHECKS
    if (keyStream) {
        keyRenderedOffMain = true;
        keyScheduledSamples = std::move(status.samples);
    } else if (liveVolume) volumeScheduledSamples = std::move(status.samples);
#endif
}
