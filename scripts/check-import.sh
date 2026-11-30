#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-import-worker.sh
source ./scripts/qm-sources.sh
xcrun clang++ -std=c++17 -O2 -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/AudioFile.cpp Cpp/EncryptedAudio.cpp Cpp/VorbisAudio.cpp Cpp/ImportProcess.cpp Cpp/ImportChecks.cpp Cpp/KeyAnalysis.cpp Cpp/PitchShift.cpp Cpp/PeakProtection.cpp \
  "${QM_SOURCES[@]}" .cpp-build/kiss_fft.o .cpp-build/kiss_fftr.o \
  -IThirdParty/qm-dsp -IThirdParty/qm-dsp/ext/kissfft -IThirdParty/qm-dsp/ext/kissfft/tools -Dkiss_fft_scalar=double \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -framework AudioToolbox -framework CoreFoundation -Wl,-rpath,"$PWD/ThirdParty/lame/install/lib" \
  -o .cpp-build/ImportChecks
check_dir="$(mktemp -d "$PWD/.cpp-build/import-checks.XXXXXX")"
if command -v ffmpeg >/dev/null; then
  ffmpeg -v error -f lavfi -i 'sine=frequency=440:duration=3:sample_rate=48000' -ac 2 -c:a libvorbis "$check_dir/tone.ogg"
fi
printf 'Focused import artifacts: %s\n' "$check_dir"
DYLD_LIBRARY_PATH="$PWD/ThirdParty/lame/install/lib" .cpp-build/ImportChecks "$check_dir" "$PWD/.cpp-build/ShengkeImport" "$@"
