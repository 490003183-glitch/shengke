#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-lame.sh
mkdir -p .cpp-build
xcrun clang++ -std=c++17 -O2 -fobjc-arc -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/AudioFile.cpp Cpp/PitchShift.cpp Cpp/App.mm \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -framework AppKit -framework AVFoundation -framework AudioToolbox \
  -framework UniformTypeIdentifiers -Wl,-rpath,@executable_path/../Frameworks \
  -o .cpp-build/ShengkeCPP
APP='dist/声刻 C++.app'
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/Resources/ThirdParty/LAME"
cp .cpp-build/ShengkeCPP "$APP/Contents/MacOS/.ShengkeCPP.new"
mv -f "$APP/Contents/MacOS/.ShengkeCPP.new" "$APP/Contents/MacOS/ShengkeCPP"
python3 - <<'PY'
import plistlib,pathlib
info=plistlib.loads(pathlib.Path('Resources/Info.plist').read_bytes())
info.update(CFBundleExecutable='ShengkeCPP',CFBundleIdentifier='local.shengke.cpp',CFBundleName='声刻 C++',CFBundleDisplayName='声刻 C++',CFBundleShortVersionString='0.7.0',CFBundleVersion='10')
pathlib.Path('dist/声刻 C++.app/Contents/Info.plist').write_bytes(plistlib.dumps(info))
PY
cp LICENSE NOTICE.md Resources/AppIcon.icns "$APP/Contents/Resources/"
cp ThirdParty/lame/install/lib/libmp3lame.0.dylib "$APP/Contents/Frameworks/.libmp3lame.new"
mv -f "$APP/Contents/Frameworks/.libmp3lame.new" "$APP/Contents/Frameworks/libmp3lame.0.dylib"
cp ThirdParty/lame/COPYING ThirdParty/lame/README.md ThirdParty/lame/remove-obsolete-symbol.patch ThirdParty/lame/lame-3.100.tar.gz scripts/build-lame.sh "$APP/Contents/Resources/ThirdParty/LAME/"
mkdir -p "$APP/Contents/Resources/ThirdParty/Signalsmith"
cp ThirdParty/signalsmith/LICENSE-Stretch.txt ThirdParty/signalsmith/UPSTREAM.json ThirdParty/signalsmith/README.md "$APP/Contents/Resources/ThirdParty/Signalsmith/"
cp ThirdParty/signalsmith/signalsmith-linear/LICENSE.txt "$APP/Contents/Resources/ThirdParty/Signalsmith/LICENSE-Linear.txt"
codesign --force --sign - "$APP/Contents/Frameworks/libmp3lame.0.dylib"
codesign --force --sign - "$APP"
printf '已构建 %s\n' "$PWD/$APP"
