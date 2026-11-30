#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-lame.sh
source ./scripts/qm-sources.sh
xcrun clang++ -std=c++17 -O2 -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/EncryptedAudio.cpp Cpp/VorbisAudio.cpp Cpp/ImportProcess.cpp Cpp/AudioFile.cpp Cpp/AudioDevices.cpp Cpp/PitchShift.cpp Cpp/PeakProtection.cpp Cpp/KeyAnalysis.cpp "${QM_SOURCES[@]}" .cpp-build/kiss_fft.o .cpp-build/kiss_fftr.o Cpp/Checks.cpp \
  -IThirdParty/qm-dsp -IThirdParty/qm-dsp/ext/kissfft -IThirdParty/qm-dsp/ext/kissfft/tools -Dkiss_fft_scalar=double \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -framework AudioToolbox -framework CoreAudio -framework CoreFoundation \
  -Wl,-rpath,"$PWD/ThirdParty/lame/install/lib" -o .cpp-build/CoreChecks
.cpp-build/CoreChecks
