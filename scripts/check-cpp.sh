#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-lame.sh
mkdir -p .cpp-build
xcrun clang++ -std=c++17 -O2 -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/AudioFile.cpp Cpp/PitchShift.cpp Cpp/Checks.cpp \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -framework AudioToolbox -framework CoreFoundation \
  -Wl,-rpath,"$PWD/ThirdParty/lame/install/lib" -o .cpp-build/CoreChecks
.cpp-build/CoreChecks
