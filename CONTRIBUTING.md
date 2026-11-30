# Contributing

Shengke is a native macOS editor for one audio file at a time. Keep the workflow direct: open a file from Finder, edit, listen and save. The three primary file actions remain overwrite in the source encoding, save a copy with a format selector (source encoding by default), and replace the source with WAV after successful verification.

## Development

1. Install Xcode or Apple Command Line Tools and Python 3.
2. Run `./scripts/build-cpp.sh` to build the C++17 / Objective-C++ preview.
3. Run `./scripts/check-cpp.sh` for audio and file safety checks.
4. Run `./scripts/check-cpp-ui.sh` in a local graphical session with an available output device. It drives only this application's own objects and event queue, with monitoring muted and isolated usage notes.
5. Format C++ sources with ClangFormat using `Cpp/.clang-format`.

`main` contains the sole maintained C++ / Objective-C++ implementation. The retired Swift implementation is available only in Git history. Pitch shifting uses pinned Signalsmith headers; key analysis uses pinned QM DSP source. Preserve upstream notices and verify dependency hashes before updates. The combined application is GPL-2.0-or-later; original project components retain MIT notices. Update `SOURCE_FILES.txt` when adding or removing public source files, so the app always includes complete corresponding source. Do not include local notes or logs in this allowlist.

Use generated test signals or files you are permitted to share. Do not submit personal recordings, application usage notes, credentials, absolute home-directory paths, build caches or reference manuals.

Audio changes should check frame counts, sample rates, channel relationships, selection boundaries, undo and output readback. Keep objective checks separate from subjective listening and hardware verification. Do not label a feature as tested merely because it builds.

Issues should include the app version, macOS version, input container/codec/sample rate/channel count, steps to reproduce, expected behavior and actual behavior. A minimal synthetic example is preferable to private audio.
