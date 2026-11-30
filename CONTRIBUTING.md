# Contributing

Shengke is a native macOS editor for one audio file at a time. Keep the workflow direct: open a file from Finder, edit, listen and save. The three primary file actions remain overwrite in the source encoding, save a copy with a format selector (source encoding by default), and replace the source with WAV after successful verification.

## Development

Key target semitone-field and stepper changes use `./scripts/check-cpp-ui.sh key-target-controls`. Check note/shift synchronization, exact octave offsets, field-editor input, limits, draft/commit/default behavior and associated undo. DSP and recognition are unchanged; do not rerun their suites.

Context Key prefill/correction changes use `./scripts/check-cpp-ui.sh key-definition`. It exercises actual QM on the bounded forward window, cancellation/stale results, source-versus-target edits, mode mapping, metadata preservation and undo with synthetic audio. Do not rerun branch, pitch, import or device suites for these UI paths.

Blank Key definitions and main-window branch-mode changes use `./scripts/check-cpp-ui.sh mode-feedback`. It covers metadata/exclusions, layout, transport, apply/cancel/undo and existing save actions with isolated data. Do not rerun unchanged plug-in DSP or unrelated suites.

Three-track graph, AU/VST3 host and automation changes use `./scripts/check-branches.sh`, followed by `./scripts/check-cpp-ui.sh branch-workspace` for affected native interactions. The latter also covers Key-delete focus and selection context menus. Plug-ins are loaded only in the helper process; preserve cancellation, fixed-delay compensation, transactional apply and temporary-file cleanup. Do not resurrect the retired two-route compressor or rerun unrelated suites. Tests use Apple AU; optional local FabFilter Pro-Q 4 VST3 checks explicitly skip when absent.

Automatic pitch protection uses `./scripts/check-peak-protection.sh` for DSP, boundaries, undo and WAV readback; `--extras` for intersample overs, gain ordering and bounded seeks; `--finite-only` for invalid intermediate output. Use `./scripts/check-cpp-ui.sh peak-protection` for actual native playback, preview, apply, Command-Z/Command-Shift-Z and cancellation. These checks are scoped to this chain; do not rerun unrelated historical suites. Preserve the common processing order and linked gain, and never bypass protection by restoring dry edge samples afterward. See [implementation and boundary limits](docs/PitchPeakProtection.md).

Shortcut strip, customization persistence and waveform cursor changes use `./scripts/check-cpp-ui.sh quick-tools`. This exercises the native controls and menus with isolated preferences and captures standard/minimum-width layouts; it does not rerun the underlying audio processors.

1. Install Xcode or Apple Command Line Tools and Python 3.
2. Run `./scripts/build-cpp.sh` to build the C++17 / Objective-C++ preview.
3. Check only the behavior affected by the change. For notes images and Key defaults, run `./scripts/check-cpp-ui.sh notes` in a local graphical session; it uses isolated notes and a private test pasteboard, and does not play audio. For plugin search, notes dismissal, Key boundary audition and document-close feedback, use `./scripts/check-cpp-ui.sh feedback`; `plugins` reruns only the plugin-list subset.
4. Key sidebar, staged pitch targets and exclusion changes use `./scripts/check-cpp-ui.sh key-workflow`; it exercises actual QM/Signalsmith processing with synthetic audio and isolated preferences. Use `key-ui` for follow-up layout, input and sidebar checks without rerunning DSP.
5. Do not rerun the complete suite, format/device matrix, or standalone source rebuild for each small edit. Use `./scripts/check-cpp.sh` or `./scripts/check-cpp-ui.sh all` only when shared audio behavior, a related failure, or an explicit request warrants it; record the reason. Passing related checks is sufficient to proceed to delivery. CI builds and verifies the signature by default; the complete core suite is an explicit workflow-dispatch option.
6. Format C++ sources with ClangFormat using `Cpp/.clang-format`.

For undo/redo menu routing and gain-control focus, run only `./scripts/check-cpp-ui.sh undo-shortcuts`. It sends native Command-Z/Command-Shift-Z equivalents through the responder chain, including text editing; direct Editor calls alone do not verify keyboard behavior.

For waveform amplitude mapping changes, use `./scripts/check-cpp-ui.sh wave-scale` only. It checks native rendered pixels at full/half/quiet levels, sample zoom and the overview without playing or processing audio.

Use `./scripts/check-cpp-ui.sh key-streaming` for pending-target playback, bounded cursor seeks, worker cancellation, transport and apply/undo. Use `key-streaming --transport-tail-only` for the narrower sidebar gain, startup pause, right-click and one-frame completion checks. `key-feedback` checks Key outer edges/context actions, then delegates to the current streaming checks instead of assuming a fully rendered preview document. All use generated audio and isolated preferences; do not rerun QM recognition, import checks or the complete Key suite.

Encrypted import and related save changes use `./scripts/check-import.sh`, then `./scripts/check-cpp-ui.sh import <printed-fixture-directory>` when native UI behavior changed. Upstream encrypted samples are optional explicit local inputs, never downloaded by tests or redistributed. See [import scope and reproduction](docs/EncryptedImport.md). Keep the import worker offline, preserve the original encrypted file, and do not enable overwrite or re-encryption.

`main` contains the sole maintained C++ / Objective-C++ implementation. The retired Swift implementation is available only in Git history. Pitch shifting uses pinned Signalsmith headers; key analysis uses pinned QM DSP source. Preserve upstream notices and verify dependency hashes before updates. The combined application is GPL-2.0-or-later; original project components retain MIT notices. Update `SOURCE_FILES.txt` when adding or removing public source files, so the app always includes complete corresponding source. Do not include local notes or logs in this allowlist.

Use generated test signals or files you are permitted to share. Do not submit personal recordings, application usage notes, credentials, absolute home-directory paths, build caches or reference manuals.

Audio changes should check the affected frame counts, sample rates, channel relationships, selection boundaries, undo or output readback. Keep objective checks separate from subjective listening and hardware verification. Do not label a feature as tested merely because it builds.

Issues should include the app version, macOS version, input container/codec/sample rate/channel count, steps to reproduce, expected behavior and actual behavior. A minimal synthetic example is preferable to private audio.
