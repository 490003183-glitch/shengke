# Parallel processing in 0.9.0

`Cpp/ParallelProcessing.*` contains the audio-independent parameter schema, streaming processor and offline apply operation. `Cpp/ParallelPanel.inc` supplies the native panel and controls. The code is original C++17 / Objective-C++; no new runtime dependency or plugin SDK is introduced.

## DSP choices

The B branch is a linked-stereo, feedforward peak compressor. Its quadratic soft knee and attack/release envelope use standard compressor building blocks described by [Giannoulis, Massberg and Reiss, JAES 2012](https://joshreiss.github.io/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf). This is an independent implementation, not a copy of the paper's companion code or an emulation of a named hardware model.

The detector takes the largest absolute channel sample, computes positive reduction in dB and follows it with separate one-pole attack/release coefficients. Time values are 1/e time constants. A fixed 3 ms lookahead is compensated by evaluating the sidechain ahead of the output source frame; both A and B use the same original frame. The initial lookahead is warmed before the first audible frame, preceding selection audio conditions the envelope, and the file tail is zero-padded only for the detector. No output samples are inserted or dropped.

The mix is `((1-mix) * A + mix * B) * outputGain`. Make-up gain belongs only to B. Parameter and audition changes use 20 ms ramps; the audio detector continues running during A-only monitoring, so changing to B does not reset the envelope. The preview queues three 512-frame buffers and remains at the same position during A/B/mix switches. Displayed reduction and output peaks follow the audible buffer, rather than the unprocessed source.

Internal selection boundaries blend to the source over up to 15 ms with complementary cosine weights; short ranges shorten the fades. Offline apply and streamed preview use the same processor and boundary calculation. There is no automatic loudness matching, clipping limiter, external sidechain or separate per-channel compressor. A/B audition uses the shared output control; applying always uses the configured mix, independently of the last audition button.

## Future effects and workflows

`ParallelSettings.effect` is a stable effect ID. Only `compressor` is accepted now; unknown IDs fail rather than silently using the wrong processor. The effect selector explicitly reserves a disabled future entry.

`encodeParallel` / `decodeParallel` round-trip schema version 1, effect ID, six compressor parameters, mix and output level. The data contains no audio, filename or current selection. A future workflow can serialize that map and apply it to the then-current selection/full audio. Workflow storage, naming and execution UI are not enabled in this release.

## Validation

Automated checks cover compression curves, knee continuity, compensated impulse/tail alignment, first-frame lookahead, mono/stereo at 44.1/48/96 kHz, linear 0/50/100% mix, output gain, stereo relationships, sample-identical streaming/offline output, smoothing, selection edges, single undo/redo, WAV24 readback, cancellation and parameter round-tripping/rejection.

Native checks exercise the menu, target range, real wheel events including AppKit's Shift-to-horizontal conversion, the actual player, uninterrupted A/B switching, reduction meter, independent output, explicit apply, dry no-op, cancellation and one-step undo. Listening is muted during automated UI checks. Musical sound quality and prolonged playback on every supported Mac are not certified by these checks.
