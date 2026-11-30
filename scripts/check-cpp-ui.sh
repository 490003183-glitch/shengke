#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
check_scope="${1:-}"
case "$check_scope" in
  notes|feedback|plugins|all) ;;
  *) printf 'Choose the related scope: notes, feedback, plugins, or explicitly all for the full suite.\n' >&2; exit 2 ;;
esac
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
case "$check_scope" in
  notes)
    notes_check_dir="$(mktemp -d "$PWD/.cpp-build/notes-checks.XXXXXX")"
    printf 'Focused check artifacts: %s\n' "$notes_check_dir"
    .cpp-build/UIChecks --notes-checks --render-preview "$notes_check_dir/ui-checked.png"
    ;;
  feedback|plugins)
    feedback_check_dir="$(mktemp -d "$PWD/.cpp-build/feedback-checks.XXXXXX")"
    printf 'Focused check artifacts: %s\n' "$feedback_check_dir"
    feedback_flag="--feedback-checks"
    if [[ "$check_scope" == plugins ]]; then feedback_flag="--plugin-checks"; fi
    .cpp-build/UIChecks "$feedback_flag" --render-preview "$feedback_check_dir/ui-checked.png"
    ;;
  all) .cpp-build/UIChecks --render-preview "$PWD/.cpp-build/ui-checked.png" ;;
  *) printf 'Unknown UI check scope: %s\n' "$1" >&2; exit 2 ;;
esac
