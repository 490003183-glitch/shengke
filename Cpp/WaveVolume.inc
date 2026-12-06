// Included inside SKWave. Compensation is committed once per gesture, from its
// retained source, so editing a node twice never compounds the previous gain.
- (double)volumeY:(double)db lane:(NSInteger)lane {
    double height = (self.bounds.size.height - 42) / self.owner->editor.state.audio.channels;
    return 34 + lane * height + 4 + (1 - faderPosition(db)) * (height - 8);
}
- (double)volumeValue:(double)y lane:(NSInteger)lane {
    double height = (self.bounds.size.height - 42) / self.owner->editor.state.audio.channels;
    return faderDBAtPosition(1 - (y - 34 - lane * height - 4) / (height - 8));
}
- (AutomationCurve *)volumeCurve {
    return volumeEditing ? &volumeDraft : &self.owner->editor.state.volume;
}
- (NSInteger)volumeHit:(NSPoint)p lane:(NSInteger *)lane {
    if (self.overview || !self.owner->editor.state.audio.frames() || p.x < [self left] ||
        p.x > self.bounds.size.width - 12 || p.y < 34)
        return -2;
    auto *c = [self volumeCurve];
    double height = (self.bounds.size.height - 42) / self.owner->editor.state.audio.channels;
    *lane = std::clamp<NSInteger>(NSInteger((p.y - 34) / height), 0,
                                  self.owner->editor.state.audio.channels - 1);
    auto hit = automationPointHit(*c, [self frameAt:p.x - 8], p, [&](const auto &point) {
        return NSMakePoint([self xAt:point.frame], [self volumeY:point.value lane:*lane]);
    });
    if (hit >= 0) return hit;
    return std::abs([self volumeY:c->at([self frameAt:p.x]) lane:*lane] - p.y) < 6 ? -1 : -2;
}
- (void)drawVolume {
    if (self.overview)
        return;
    auto *c = [self volumeCurve];
    for (int lane = 0; lane < self.owner->editor.state.audio.channels; ++lane) {
        NSBezierPath *path = [NSBezierPath bezierPath];
        for (int x = [self left]; x < self.bounds.size.width - 12; ++x) {
            NSPoint p = NSMakePoint(x, [self volumeY:c->at([self frameAt:x]) lane:lane]);
            if (x == int([self left]))
                [path moveToPoint:p];
            else
                [path lineToPoint:p];
        }
        [color(1, .83, .42, .95) setStroke];
        path.lineWidth = 1.5;
        [path stroke];
        for (const auto &p : c->points) {
            double x = [self xAt:p.frame];
            if (x < [self left] || x > self.bounds.size.width - 12)
                continue;
            [color(1, .88, .57) setFill];
            [[NSBezierPath
                bezierPathWithOvalInRect:NSMakeRect(x - 4, [self volumeY:p.value lane:lane] - 4, 8,
                                                    8)] fill];
        }
        double value = volumeEditing && volumePoint >= 0 && volumePoint < NSInteger(c->points.size())
                           ? c->points[volumePoint].value : c->at([self frameAt:[self left]]);
        label(value <= branchSilenceDB ? @"补偿 −∞"
                                       : [NSString stringWithFormat:@"补偿 %+.1f dB", value],
              NSMakePoint([self left] + 5, [self volumeY:value lane:lane] - 17), 10,
              color(1, .88, .57));
    }
}
- (BOOL)beginVolume:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger lane = 0, hit = [self volumeHit:p lane:&lane];
    volumeEraseGesture = (event.modifierFlags & NSEventModifierFlagOption) != 0;
    if (volumeEraseGesture) {
        [self.window makeFirstResponder:self];
        if (hit >= 0) { volumePoint = hit; [self removeVolumePoint:nil]; }
        return YES; // Eraser on empty space must not add, select, pan, or stop playback.
    }
    if (hit == -2) return NO;
    [self.owner flushGain];
    [self.window makeFirstResponder:self];
    volumeDraft = self.owner->editor.state.volume;
    volumeEditing = YES;
    volumeChanged = NO;
    volumeLane = lane;
    volumePoint = hit;
    if (hit == -1) {
        Frame f = std::min([self frameAt:p.x], self.owner->editor.state.audio.frames() - 1);
        volumeDraft.put(f, std::min(volumeDraft.at(f), branchFaderMaxDB));
        for (size_t i = 0; i < volumeDraft.points.size(); ++i)
            if (volumeDraft.points[i].frame == f)
                volumePoint = i;
        volumeChanged = YES;
    }
    volumeDragStartY = p.y;
    volumeDragStartDB = volumePoint < 0 ? volumeDraft.value : volumeDraft.points[volumePoint].value;
    [self previewVolume];
    return YES;
}
- (void)dragVolume:(NSEvent *)event {
    if (self.owner.volumeCommitPending)
        return;
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    const double dy = p.y - volumeDragStartY;
    const double db = dy == 0 ? volumeDragStartDB :
        [self volumeValue:[self volumeY:volumeDragStartDB lane:volumeLane] + dy lane:volumeLane];
    if (volumePoint < 0)
        volumeDraft.value = db;
    else {
        Frame lo = volumePoint ? volumeDraft.points[volumePoint - 1].frame + 1 : 0;
        Frame hi = volumePoint + 1 < NSInteger(volumeDraft.points.size())
                       ? volumeDraft.points[volumePoint + 1].frame - 1
                       : self.owner->editor.state.audio.frames() - 1;
        volumeDraft.points[volumePoint] = {std::clamp([self frameAt:p.x], lo, hi), db};
    }
    volumeChanged = YES;
    [self previewVolume];
}
- (void)previewVolume {
    if (self.owner->liveVolume)
        self.owner->liveVolume->setCurve(volumeDraft);
    self.needsDisplay = YES;
    self.owner.root.overview.needsDisplay = YES;
}
- (void)finishVolume {
    if (!volumeEditing || self.owner.volumeCommitPending)
        return;
    if (!volumeChanged) {
        volumeEditing = NO;
        [self.owner refresh];
        return;
    }
    // Keep the live draft sounding while a worker renders the undoable final edit.
    // Only the completed result is committed; the player and its sample clock are untouched.
    self.owner.volumeCommitPending = YES;
    self.owner.status = @"正在写入音量补偿 · 播放继续";
    State original = self.owner->editor.state;
    AutomationCurve curve = volumeDraft;
    auto output = std::make_shared<Document>();
    __weak SKWave *weak = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::string error;
        try {
            *output = renderVolumeCurve(original, curve);
        } catch (const std::exception &e) {
            error = e.what();
        }
        bool worker = !NSThread.isMainThread;
        dispatch_async(dispatch_get_main_queue(), ^{
            SKWave *wave = weak;
            if (!wave)
                return;
            SKApp *app = wave.owner;
            app.volumeCommitPending = NO;
            wave->volumeEditing = NO;
#ifdef SK_UI_CHECKS
            app->volumeRenderedOffMain = worker;
#endif
            const auto &current = app->editor.state.audio;
            bool samePCM = current.channels == original.audio.channels &&
                           current.rate == original.audio.rate &&
                           current.pieces.size() == original.audio.pieces.size();
            for (size_t i = 0; samePCM && i < current.pieces.size(); ++i) {
                const auto &a = current.pieces[i], &b = original.audio.pieces[i];
                samePCM = a.asset == b.asset && a.offset == b.offset && a.count == b.count;
            }
            if (!samePCM) {
                if (app->liveVolume)
                    app->liveVolume->setSource(
                        app->editor.state.volumeBase ? *app->editor.state.volumeBase : current,
                        app->editor.state.volume, app->editor.state.selection,
                        app->editor.pendingDB, app->editor.gainFadeMS);
                app.status = @"音频已改变，本次补偿未提交";
                [app refresh];
                return;
            }
            if (error.empty()) {
                // A background Key analysis may have completed during the render.
                output->keys = current.keys;
                output->markers = current.markers;
                app->editor.commitVolumeCurve(*output, curve);
                if (app->liveVolume && app->playback.revision == original.audio.revision)
                    app->playback = app->editor.state.audio;
                app.status = @"音量补偿已应用 · ⌘Z 可撤销";
            } else {
                if (app->liveVolume)
                    app->liveVolume->setCurve(original.volume);
                app.status = ns(error);
            }
            [app refresh];
        });
    });
    [self.owner refresh];
}
- (void)removeVolumePoint:(id)sender {
    if (![self.owner canEdit])
        return;
    [self.owner flushGain];
    volumeDraft = self.owner->editor.state.volume;
    if (volumePoint < 0 || volumePoint >= NSInteger(volumeDraft.points.size()))
        return;
    volumeDraft.points.erase(volumeDraft.points.begin() + volumePoint);
    volumeEditing = volumeChanged = YES;
    [self previewVolume];
    [self finishVolume];
}
- (void)resetVolume:(id)sender {
    if (![self.owner canEdit])
        return;
    [self.owner flushGain];
    volumeDraft = {};
    volumeEditing = volumeChanged = YES;
    [self previewVolume];
    [self finishVolume];
}
- (BOOL)volumeMenu:(NSEvent *)event {
    NSInteger lane = 0;
    volumePoint =
        [self volumeHit:[self convertPoint:event.locationInWindow fromView:nil] lane:&lane];
    if (volumePoint == -2)
        return NO;
    NSMenu *menu = [NSMenu new];
    if (volumePoint >= 0) {
        NSMenuItem *item = [menu addItemWithTitle:@"删除音量补偿节点"
                                           action:@selector(removeVolumePoint:)
                                    keyEquivalent:@""];
        item.target = self;
    }
    NSMenuItem *reset =
        [menu addItemWithTitle:@"音量补偿归零" action:@selector(resetVolume:) keyEquivalent:@""];
    reset.target = self;
    [NSMenu popUpContextMenu:menu withEvent:event forView:self];
    return YES;
}
