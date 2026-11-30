#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-lame.sh
source ./scripts/qm-sources.sh
xcrun clang++ -std=c++17 -O2 -fobjc-arc -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/AudioFile.cpp Cpp/AudioDevices.cpp Cpp/PitchShift.cpp Cpp/KeyAnalysis.cpp Cpp/ParallelProcessing.cpp "${QM_SOURCES[@]}" .cpp-build/kiss_fft.o .cpp-build/kiss_fftr.o Cpp/App.mm \
  -IThirdParty/qm-dsp -IThirdParty/qm-dsp/ext/kissfft -IThirdParty/qm-dsp/ext/kissfft/tools -Dkiss_fft_scalar=double \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -framework AppKit -framework AVFoundation -framework AudioToolbox -framework CoreAudio \
  -framework UniformTypeIdentifiers -Wl,-rpath,@executable_path/../Frameworks \
  -o .cpp-build/ShengkeCPP
APP='dist/声刻 C++.app'
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/Resources/ThirdParty/LAME"
cp .cpp-build/ShengkeCPP "$APP/Contents/MacOS/.ShengkeCPP.new"
mv -f "$APP/Contents/MacOS/.ShengkeCPP.new" "$APP/Contents/MacOS/ShengkeCPP"
python3 - <<'PY'
import plistlib,pathlib
info=plistlib.loads(pathlib.Path('Resources/Info.plist').read_bytes())
info.update(CFBundleExecutable='ShengkeCPP',CFBundleIdentifier='local.shengke.cpp',CFBundleName='声刻 C++',CFBundleDisplayName='声刻 C++',CFBundleShortVersionString='0.11.0',CFBundleVersion='14')
pathlib.Path('dist/声刻 C++.app/Contents/Info.plist').write_bytes(plistlib.dumps(info))
PY
cp LICENSE LICENSE-MIT NOTICE.md Resources/AppIcon.icns "$APP/Contents/Resources/"
cp ThirdParty/lame/install/lib/libmp3lame.0.dylib "$APP/Contents/Frameworks/.libmp3lame.new"
mv -f "$APP/Contents/Frameworks/.libmp3lame.new" "$APP/Contents/Frameworks/libmp3lame.0.dylib"
cp ThirdParty/lame/COPYING ThirdParty/lame/README.md ThirdParty/lame/remove-obsolete-symbol.patch ThirdParty/lame/lame-3.100.tar.gz scripts/build-lame.sh "$APP/Contents/Resources/ThirdParty/LAME/"
mkdir -p "$APP/Contents/Resources/ThirdParty/Signalsmith"
cp ThirdParty/signalsmith/LICENSE-Stretch.txt ThirdParty/signalsmith/UPSTREAM.json ThirdParty/signalsmith/README.md "$APP/Contents/Resources/ThirdParty/Signalsmith/"
cp ThirdParty/signalsmith/signalsmith-linear/LICENSE.txt "$APP/Contents/Resources/ThirdParty/Signalsmith/LICENSE-Linear.txt"
mkdir -p "$APP/Contents/Resources/ThirdParty/QM"
cp ThirdParty/qm-dsp/COPYING ThirdParty/qm-dsp/UPSTREAM.json ThirdParty/qm-dsp/INTEGRATION.md "$APP/Contents/Resources/ThirdParty/QM/"
cp ThirdParty/qm-dsp/ext/kissfft/COPYING "$APP/Contents/Resources/ThirdParty/QM/LICENSE-KissFFT.txt"
python3 scripts/package-source.py "$APP/Contents/Resources/CorrespondingSource.zip"
codesign --force --sign - "$APP/Contents/Frameworks/libmp3lame.0.dylib"
codesign --force --sign - "$APP"
printf '已构建 %s\n' "$PWD/$APP"
