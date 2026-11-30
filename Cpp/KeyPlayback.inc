// Included inside SKApp. DSP runs on a worker; only completed buffers touch AVAudioPlayerNode.
- (void)fillKeyPlayback {
    if (!keyStream || keyRenderPending || outstanding >= 3 || (!self.playing && !self.paused))
        return;
    bool looping = self.loop && !self.previewing;
    if (scheduled >= playRange.end) {
        if (!looping)
            return;
        scheduled = playRange.begin;
    }
    Frame start = scheduled;
    Range range = playRange;
    bool shortLoop = looping && range.size() < 4096;
    Frame count = shortLoop ? 4096 : std::min<Frame>(4096, range.end - start);
    auto stream = keyStream;
    auto cancelled = keyPlaybackCancellation;
    auto samples = std::make_shared<std::vector<float>>();
    int channels = playback.channels;
    uint64_t token = generation;
    keyRenderPending = true;
    __weak SKApp *weak = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::string failure;
        bool worker = !NSThread.isMainThread;
        try {
            auto stop = [cancelled] { return cancelled->load(); };
            if (shortLoop) {
                auto period = stream->render(range, stop);
                samples->resize(size_t(count) * channels);
                for (Frame i = 0; i < count; ++i)
                    for (int c = 0; c < channels; ++c)
                        (*samples)[size_t(i) * channels + c] =
                            period[size_t((start - range.begin + i) % range.size()) * channels + c];
            } else
                *samples = stream->render({start, start + count}, stop);
        } catch (const std::exception &e) {
            failure = e.what();
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            SKApp *s = weak;
            if (!s || s->generation != token || s->keyStream != stream)
                return;
            s->keyRenderPending = false;
            if (!failure.empty()) {
                [s stop];
                s.status = ns(failure);
                [s refresh];
                return;
            }
            AVAudioFormat *format =
                [[AVAudioFormat alloc] initStandardFormatWithSampleRate:s->playback.rate
                                                               channels:channels];
            AVAudioPCMBuffer *buffer = [[AVAudioPCMBuffer alloc]
                initWithPCMFormat:format
                    frameCapacity:AVAudioFrameCount(std::max<Frame>(count, 256))];
            buffer.frameLength = AVAudioFrameCount(std::max<Frame>(count, 256));
            float peaks[2] = {0, 0};
            for (int c = 0; c < channels; ++c)
                std::fill_n(buffer.floatChannelData[c], buffer.frameLength, 0.f);
            for (Frame i = 0; i < count; ++i) {
                for (int c = 0; c < channels; ++c) {
                    float v = (*samples)[size_t(i) * channels + c];
                    buffer.floatChannelData[c][i] = v;
                    if (c < 2)
                        peaks[c] = std::max(peaks[c], std::abs(v));
                }
            }
            s->keyPlaybackMeters.push_back({s->keyMeterFrames,
                                            s->keyMeterFrames + count,
                                            0,
                                            {peaks[0], channels == 1 ? peaks[0] : peaks[1]}});
            s->keyMeterFrames += count;
            s->scheduled = shortLoop ? range.begin + (start - range.begin + count) % range.size()
                                     : start + count;
#ifdef SK_UI_CHECKS
            s->keyRenderedOffMain = worker;
            // Capture the actual post-gain samples sent to the player, capped for test memory.
            if (s->keyScheduledSamples.size() < size_t(s->playback.rate * channels * 2))
                for (Frame i = 0; i < count; ++i)
                    for (int c = 0; c < channels; ++c)
                        s->keyScheduledSamples.push_back(buffer.floatChannelData[c][i]);
#endif
            ++s->outstanding;
            [s.player scheduleBuffer:buffer
                completionCallbackType:AVAudioPlayerNodeCompletionDataPlayedBack
                     completionHandler:^(AVAudioPlayerNodeCompletionCallbackType type) {
                         dispatch_async(dispatch_get_main_queue(), ^{
                             SKApp *current = weak;
                             if (!current || current->generation != token)
                                 return;
                             --current->outstanding;
                             [current fillPlayback];
                             if (!current->outstanding) {
                                 if (current->keyRenderPending) {
                                     // Freeze the transport if the worker falls behind; never skip
                                     // audio.
                                     [current.player pause];
                                     current->keyPlaybackStarted = false;
                                 } else {
                                     [current stop];
                                     current.status = @"播放结束";
                                     [current refresh];
                                 }
                             }
                         });
                     }];
            if (!s->keyPlaybackStarted &&
                (s->outstanding >= 2 || (!looping && s->scheduled >= range.end))) {
                s->keyPlaybackStarted = true;
                if (!s.paused)
                    [s.player play];
            }
            [s fillPlayback];
        });
    });
}
