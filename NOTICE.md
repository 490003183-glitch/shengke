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

## Reference software

This is an independent audio editor inspired by single-file waveform editing workflows. It is not affiliated with or endorsed by Felt Tip. Sound Studio is referenced only to identify the product used for workflow research.

No Sound Studio manual, webpage snapshot, screenshot, icon or source code is included in this public repository. Reference material remains with its respective owners; consult the [official documentation](https://www.felttip.com/ss/reference.html) and [release notes](https://www.felttip.com/ss/release-notes.html).

Apple system frameworks and SF Symbols are used through macOS APIs and are not redistributed as open-source components of this project.
