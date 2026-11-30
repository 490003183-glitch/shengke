# QM Key Detector integration

Shengke uses `GetKeyMode`, the actual key-detection DSP core used by the [QM Vamp Key Detector](https://github.com/c4dm/qm-vamp-plugins), directly in its C++ offline analysis worker. It does not load a Vamp plugin or require a Vamp SDK/host. The core estimates 24 major/minor keys from chroma and profile correlations.

- [QM DSP](https://github.com/c4dm/qm-dsp), fixed commit `e34a3cc188332ed7c33cd9257ef164de5b587191`.
- QM Vamp wrapper inspected at `c918afc070f79489758bb2dab6895972bd82066b`.
- Unmodified required source files are vendored here; `UPSTREAM.json` contains their SHA-256 hashes. Unused DSP algorithms and the Vamp wrapper are omitted.
- QM DSP retains **GPL-2.0-or-later**; see `COPYING` and file headers. Included KissFFT retains its BSD license at `ext/kissfft/COPYING`.

## Adapter behavior

`Cpp/KeyAnalysis.cpp` configures `hpcpAverage` in **seconds**, as implemented by QM DSP. The historic Vamp parameter wording must not be mistaken for the core's units. Default analysis window: 8 seconds; minimum output region: 4 seconds. Chroma frame overlap is 1; median averaging is reduced to one frame. Shengke handles the minimum-duration segmentation explicitly, rather than sorting categorical key numbers through QM's median stage.

Short automatic regions merge into a neighboring longer region. Analysis labels are centered on their trailing analysis windows; boundaries remain estimates, not sample-accurate musical change detection. Manually confirmed regions are overlaid after reanalysis, keeping their exact boundaries and key; they may be shorter than the chosen automatic minimum.

Stereo is averaged unless phase cancellation would strongly reduce the signal, in which case the higher-energy channel is used. Very quiet blocks are marked unknown. The difference between the strongest two correlations supplies an **uncertainty heuristic, not a calibrated probability**; clips shorter than the analysis window are always flagged uncertain.

The 24 synthetic major/minor cadence fixtures produced the expected duration-dominant keys in the recorded test. Some individual chords were incorrectly split into separate key regions. This is not a real-music accuracy evaluation, and the exact number of output regions is not an accuracy guarantee. Users can adjust windows, audition, move boundaries and confirm/correct each region. No claim is made for modal music, atonality, detuned recordings or every musical genre.

## Distribution

The combined application is distributed under GPL-2.0-or-later, with original MIT notices retained in `LICENSE-MIT`. The app includes full corresponding source for Shengke and the vendored dependencies in `Contents/Resources/CorrespondingSource.zip`, including build scripts and license files. Extract and run `bash scripts/build-cpp.sh` on macOS with Apple Command Line Tools and Python 3. The public file allowlist is `SOURCE_FILES.txt`; no private notes, test audio or local logs belong in this archive.
