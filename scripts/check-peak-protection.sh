#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ "${1:-}" == --finite-only ]]; then
  mkdir -p .cpp-build
  xcrun clang++ -std=c++17 -O2 Cpp/PeakProtection.cpp Cpp/PeakFiniteChecks.cpp -o .cpp-build/PeakFiniteChecks
  .cpp-build/PeakFiniteChecks
  exit
fi
./scripts/build-lame.sh
source ./scripts/qm-sources.sh
xcrun clang++ -std=c++17 -O2 -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/AudioFile.cpp Cpp/EncryptedAudio.cpp Cpp/VorbisAudio.cpp Cpp/ImportProcess.cpp \
  Cpp/KeyAnalysis.cpp Cpp/PitchShift.cpp Cpp/PeakProtection.cpp Cpp/PeakProtectionChecks.cpp \
  "${QM_SOURCES[@]}" .cpp-build/kiss_fft.o .cpp-build/kiss_fftr.o \
  -IThirdParty/qm-dsp -IThirdParty/qm-dsp/ext/kissfft -IThirdParty/qm-dsp/ext/kissfft/tools -Dkiss_fft_scalar=double \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith \
  -framework AudioToolbox -framework CoreFoundation -framework Accelerate \
  -Wl,-rpath,"$PWD/ThirdParty/lame/install/lib" -o .cpp-build/PeakProtectionChecks
peak_check_dir="$(mktemp -d "$PWD/.cpp-build/peak-protection.XXXXXX")"
printf 'Peak protection artifacts: %s\n' "$peak_check_dir"
.cpp-build/PeakProtectionChecks "$peak_check_dir" "$@"
