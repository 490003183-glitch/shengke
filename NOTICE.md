# Licenses and attribution

The combined Shengke application, including QM DSP, is distributed under **GNU GPL version 2 or (at your option) any later version**; see [LICENSE](LICENSE). This does not replace the compatible original licenses of individual components.

Original Shengke / Wave Studio code, documentation and the generated waveform icon are provided under the [MIT License](LICENSE-MIT). The icon is drawn by [Cpp/Icon.mm](Cpp/Icon.mm).

## QM Key Detector / QM DSP

Key recognition directly uses the `GetKeyMode` DSP core from Queen Mary University of London's [QM DSP](https://github.com/c4dm/qm-dsp), also used by [QM Vamp Plugins](https://github.com/c4dm/qm-vamp-plugins). It is GPL-2.0-or-later. The required upstream sources are included unmodified, with exact revisions and SHA-256 checksums in [UPSTREAM.json](ThirdParty/qm-dsp/UPSTREAM.json).

- [Full QM GPL license](ThirdParty/qm-dsp/COPYING)
- [Integration, units and evaluation limits](ThirdParty/qm-dsp/INTEGRATION.md)
- [KissFFT BSD license](ThirdParty/qm-dsp/ext/kissfft/COPYING)

The app bundle contains GPL and component license notices, plus `Contents/Resources/CorrespondingSource.zip`: the full public source, all required vendored dependencies, resources and build scripts. Extract it and run `bash scripts/build-cpp.sh` with macOS, Apple Command Line Tools and Python 3. No Swift source or proprietary plugin SDK is required. The source package is built from the explicit public allowlist `SOURCE_FILES.txt`; it does not contain private usage notes or reference manuals. Rebuilding signs with your own local ad-hoc identity and needs no developer signing key.

MIT/Expat and the included BSD terms are compatible with the GPL combined distribution; LAME is dynamically linked under its compatible LGPL terms. See the [GNU license list](https://www.gnu.org/licenses/license-list.html) and [license compatibility guidance](https://www.gnu.org/licenses/license-compatibility.html). Preserve all upstream notices when redistributing.

## LAME

MP3 encoding dynamically links to LAME 3.100, which retains its upstream GNU Library General Public License version 2 or later. The MIT license does not replace any upstream license.

- [Dependency details](ThirdParty/lame/README.md)
- [Upstream COPYING](ThirdParty/lame/COPYING)
- [Corresponding source archive](ThirdParty/lame/lame-3.100.tar.gz)
- [Local symbol-list patch](ThirdParty/lame/remove-obsolete-symbol.patch)
- [Rebuild script](scripts/build-lame.sh)

The source archive also contains upstream tools and build files with their own notices. Preserve those notices. The application bundle contains the replaceable LAME dylib, full license, corresponding source archive, patch and rebuild script. The build script uses local ad-hoc signing; it does not enable hardened runtime or library validation. After replacing a library in a locally built app, re-sign the bundle before running it.

## Signalsmith Stretch and Linear

Pitch shifting uses Signalsmith Stretch 1.3.2 and Signalsmith Linear 0.6.6, both MIT licensed. Unmodified upstream headers and exact revisions/checksums are vendored in [ThirdParty/signalsmith](ThirdParty/signalsmith/README.md). Preserve the separate [Stretch license](ThirdParty/signalsmith/LICENSE-Stretch.txt) and [Linear license](ThirdParty/signalsmith/signalsmith-linear/LICENSE.txt); both notices are also included in the app bundle.

## Signalsmith Basics limiter and DSP

Automatic pitch peak protection uses Signalsmith Basics 1.0.1 (`20b055640478c4afe58ac6f05ee6a75f064d9fcb`) and its pinned DSP headers (`89d19acd59e9decfe2c86d2af2bd8586c33ff3d1`), copyright Signalsmith Audio Ltd. / Geraint Luff. Preserve the [Basics MIT license](ThirdParty/signalsmith-basics/LICENSE.txt), [DSP MIT license](ThirdParty/signalsmith-basics/modules/dsp/LICENSE.txt), and the STFX header's [Boost Software License](ThirdParty/signalsmith-basics/include/stfx/LICENSE-Boost.txt). The STFX C++17 compatibility patch, exact sources and checksums are in [UPSTREAM.json](ThirdParty/signalsmith-basics/UPSTREAM.json); the limiter DSP is unmodified. Component licenses and full corresponding source are bundled with the app. The added FIR oversampling, output detector and linked residual gain correction are Shengke code.

## Unlock Music algorithms and stb_vorbis

Local encrypted-audio import uses a C++ adaptation of selected [Unlock Music mirror](https://github.com/Feng11z/unlock-music) algorithms (MIT, Copyright 2019–2023 MengYX). The TEA routine also retains the Go Authors' BSD-3-Clause notice. Exact reference revisions, file hashes and selected original sources are in [ThirdParty/unlock-music/UPSTREAM.json](ThirdParty/unlock-music/UPSTREAM.json), with [MIT](ThirdParty/unlock-music/LICENSE) and [Go BSD](ThirdParty/unlock-music/LICENSE-Go) licenses. The application does not include or use an online conversion service.

Ogg Vorbis decoding uses [stb_vorbis](ThirdParty/stb/UPSTREAM.json), selecting alternative A, the [MIT license](ThirdParty/stb/LICENSE). Copyright and contributor notices remain in the unmodified vendored source. These components' licenses and the complete corresponding C++ source are included in the app. Upstream music test fixtures are not redistributed.

## libebur128 loudness measurement

The playback loudness meter uses unmodified libebur128 1.2.6, commit `67b33abe1558160ed76ada1322329b0e9e058b02`, copyright Jan Kokemüller, under the [MIT license](ThirdParty/libebur128/COPYING). Exact sources and checksums are in [UPSTREAM.json](ThirdParty/libebur128/UPSTREAM.json). The C++ wrapper displays momentary, short-term and gated integrated LUFS for the current playback, before monitor gain. It uses bounded histogram history, not the library's true-peak mode. Preserve the license and upstream source; both are included in the application bundle.

## Reference software

This is an independent audio editor inspired by single-file waveform editing workflows. It is not affiliated with or endorsed by Felt Tip. Sound Studio is referenced only to identify the product used for workflow research.

No Sound Studio manual, webpage snapshot, screenshot, icon or source code is included in this public repository. Reference material remains with its respective owners; consult the [official documentation](https://www.felttip.com/ss/reference.html) and [release notes](https://www.felttip.com/ss/release-notes.html).

Apple system frameworks and SF Symbols are used through macOS APIs and are not redistributed as open-source components of this project.

## Steinberg VST3 interfaces

The independent plug-in host uses selected VST3 SDK 3.8.1 interfaces and FUnknown/UString implementations from commit `4f547e8e102b47de4a8b8aaf343c73b700786372`, copyright 2026 Steinberg Media Technologies GmbH, under the [MIT license](ThirdParty/vst3/pluginterfaces/LICENSE.txt). Source revisions and local checksums are in [UPSTREAM.json](ThirdParty/vst3/UPSTREAM.json). Preserve the notice and license with redistributions. VST is a trademark of Steinberg Media Technologies GmbH; no endorsement is implied. Third-party installed audio plug-ins are not bundled or relicensed by this project.
