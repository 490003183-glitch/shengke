#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-lame.sh
source ./scripts/qm-sources.sh
xcrun clang++ -std=c++17 -O2 -fobjc-arc -DSK_UI_CHECKS -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/AudioFile.cpp Cpp/AudioDevices.cpp Cpp/PitchShift.cpp Cpp/KeyAnalysis.cpp Cpp/ParallelProcessing.cpp "${QM_SOURCES[@]}" .cpp-build/kiss_fft.o .cpp-build/kiss_fftr.o Cpp/App.mm \
  -IThirdParty/qm-dsp -IThirdParty/qm-dsp/ext/kissfft -IThirdParty/qm-dsp/ext/kissfft/tools -Dkiss_fft_scalar=double \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -framework AppKit -framework AVFoundation -framework AudioToolbox -framework CoreAudio \
  -framework UniformTypeIdentifiers -Wl,-rpath,"$PWD/ThirdParty/lame/install/lib" \
  -o .cpp-build/UIChecks
.cpp-build/UIChecks --render-preview "$PWD/.cpp-build/ui-checked.png"
