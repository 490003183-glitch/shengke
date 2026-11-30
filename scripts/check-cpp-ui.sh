#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-lame.sh
mkdir -p .cpp-build
xcrun clang++ -std=c++17 -O2 -fobjc-arc -DSK_UI_CHECKS -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/AudioFile.cpp Cpp/PitchShift.cpp Cpp/App.mm \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -framework AppKit -framework AVFoundation -framework AudioToolbox \
  -framework UniformTypeIdentifiers -Wl,-rpath,"$PWD/ThirdParty/lame/install/lib" \
  -o .cpp-build/UIChecks
.cpp-build/UIChecks --render-preview "$PWD/.cpp-build/ui-checked.png"
