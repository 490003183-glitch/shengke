#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
check_scope="${1:-}"
case "$check_scope" in
  selection-edges|track-feedback|loudness-controls|playback|live-volume|gain-controls|branch-feedback|live-editor|branch-rack|branch-controls|key-split|key-target-controls|key-definition|mode-feedback|branch-workspace|peak-protection|quick-tools|undo-shortcuts|wave-scale|key-streaming|key-feedback|import|notes|feedback|plugins|key-workflow|key-ui|all) ;;
  *) printf 'Choose the related scope: key-split, peak-protection, quick-tools, undo-shortcuts, wave-scale, key-streaming, key-feedback, import, notes, feedback, plugins, key-workflow, key-ui, or explicitly all for the full suite.\n' >&2; exit 2 ;;
esac
./scripts/build-lame.sh
if [[ "$check_scope" == branch-feedback || "$check_scope" == live-editor || "$check_scope" == plugins || "$check_scope" == branch-rack || "$check_scope" == gain-controls || "$check_scope" == branch-controls || "$check_scope" == mode-feedback || "$check_scope" == branch-workspace || "$check_scope" == all ]]; then ./scripts/build-plugin-worker.sh; fi
if [[ "$check_scope" == import ]]; then
  if [[ $# -ne 2 || ! -d "$2" ]]; then printf 'Pass the fixture directory produced by check-import.sh.\n' >&2; exit 2; fi
  ./scripts/build-import-worker.sh
fi
source ./scripts/qm-sources.sh
xcrun clang -std=c99 -O2 -mmacosx-version-min=14.0 -c ThirdParty/libebur128/ebur128.c -o .cpp-build/ebur128.o
xcrun clang++ -std=c++17 -O2 -fobjc-arc -DSK_UI_CHECKS -mmacosx-version-min=14.0 \
  Cpp/Core.cpp Cpp/EncryptedAudio.cpp Cpp/VorbisAudio.cpp Cpp/ImportProcess.cpp Cpp/AudioFile.cpp Cpp/AudioDevices.cpp Cpp/PitchShift.cpp Cpp/PeakProtection.cpp Cpp/KeyAnalysis.cpp Cpp/BranchGraph.cpp Cpp/PluginProcess.mm "${QM_SOURCES[@]}" .cpp-build/kiss_fft.o .cpp-build/kiss_fftr.o .cpp-build/ebur128.o Cpp/App.mm \
  -IThirdParty/qm-dsp -IThirdParty/qm-dsp/ext/kissfft -IThirdParty/qm-dsp/ext/kissfft/tools -Dkiss_fft_scalar=double \
  -DSIGNALSMITH_USE_ACCELERATE -IThirdParty/signalsmith -framework Accelerate \
  -IThirdParty/lame/install/include -LThirdParty/lame/install/lib -lmp3lame \
  -framework AppKit -framework AVFoundation -framework AudioToolbox -framework CoreAudio \
  -framework UniformTypeIdentifiers -Wl,-rpath,"$PWD/ThirdParty/lame/install/lib" \
  -o .cpp-build/UIChecks
case "$check_scope" in
  selection-edges|track-feedback)
    fixture="$(mktemp -d "$PWD/.cpp-build/$check_scope.XXXXXX")"
    ffmpeg -v error -f lavfi -i color=s=32x32:r=2 -f lavfi -i sine=frequency=440:sample_rate=48000 \
      -t 5 -ac 2 -c:v mpeg4 -c:a aac "$fixture/input.mp4"
    .cpp-build/UIChecks "--$check_scope-checks" --render-preview "$fixture/ui.png" &
    ui_pid=$!
    for ((i=0; i<200; ++i)); do
      [[ -e "$fixture/ready-to-save" ]] && break
      kill -0 "$ui_pid" 2>/dev/null || break
      sleep .1
    done
    if [[ -e "$fixture/ready-to-save" ]]; then
      osascript -l JavaScript - "$ui_pid" <<'JS' || { kill "$ui_pid" 2>/dev/null || true; wait "$ui_pid" || true; exit 1; }
function run(args) {
  const process = Application('System Events').applicationProcesses.whose({unixId: Number(args[0])})()[0];
  const sheet = process.windows()[0].sheets()[0];
  for (const button of sheet.splitterGroups()[0].buttons()) {
    if (['Save', '保存', '存储', '儲存'].includes(button.name()) && button.enabled()) {
      button.click();
      return;
    }
  }
  throw Error('Could not find the Save button in the test sheet');
}
JS
    fi
    wait "$ui_pid"
    ;;
  loudness-controls)
    loudness_dir="$(mktemp -d "$PWD/.cpp-build/loudness-controls.XXXXXX")"
    printf "Loudness artifacts: %s\n" "$loudness_dir"
    .cpp-build/UIChecks --loudness-controls-checks --render-preview "$loudness_dir/ui-checked.png"
    ;;
  playback)
    playback_dir="$(mktemp -d "$PWD/.cpp-build/playback.XXXXXX")"
    .cpp-build/UIChecks --playback-checks --render-preview "$playback_dir/ui-checked.png"
    ;;
  live-volume)
    live_dir="$(mktemp -d "$PWD/.cpp-build/live-volume.XXXXXX")"
    printf "Live volume artifacts: %s\n" "$live_dir"
    .cpp-build/UIChecks --live-volume-checks --render-preview "$live_dir/ui-checked.png"
    ;;
  gain-controls)
    gain_dir="$(mktemp -d "$PWD/.cpp-build/gain-controls.XXXXXX")"
    printf "Gain control artifacts: %s\n" "$gain_dir"
    .cpp-build/UIChecks --gain-controls-checks --render-preview "$gain_dir/ui-checked.png"
    ;;
  branch-feedback)
    fixture="$(mktemp -d "$PWD/.cpp-build/branch-feedback.XXXXXX")"
    .cpp-build/UIChecks --branch-feedback-checks --render-preview "$fixture/ui.png"
    ;;
  live-editor)
    fixture="$(mktemp -d "$PWD/.cpp-build/live-editor.XXXXXX")"
    printf 'Live editor fixture: %s\n' "$fixture"
    .cpp-build/UIChecks --live-editor-checks --render-preview "$fixture/ui.png" &
    ui_pid=$!
    for ((i=0; i<200; ++i)); do
      [[ -s "$fixture/editor-pid" ]] && break
      kill -0 "$ui_pid" 2>/dev/null || break
      sleep .1
    done
    if [[ -s "$fixture/editor-pid" ]]; then
      if osascript -l JavaScript scripts/check-clear-controls.js "$(cat "$fixture/editor-pid")"; then
        touch "$fixture/gesture-done"
      fi
    fi
    wait "$ui_pid"
    ;;
  branch-rack)
    rack_dir="$(mktemp -d "$PWD/.cpp-build/branch-rack.XXXXXX")"
    printf 'Branch rack checks: %s\n' "$rack_dir"
    for mode in render quit-clean quit-discard quit-save quit-copy-cancel; do
      fixture="$rack_dir/$mode"
      mkdir -p "$fixture"
      .cpp-build/UIChecks --branch-rack-checks "--$mode" --render-preview "$fixture/ui.png"
      if [[ "$mode" != render ]]; then
        IFS= read -r cache_prefix < "$fixture/cache-prefix.txt"
        if compgen -G "${cache_prefix}*" > /dev/null; then exit 1; fi
        cmp "$fixture/source.wav" "$fixture/expected.wav"
        printf 'PASS %s with original source policy and no private plugin cache\n' "$mode"
      fi
    done
    ;;
  branch-controls)
    branch_controls_dir="$(mktemp -d "$PWD/.cpp-build/branch-controls.XXXXXX")"
    printf "Branch control artifacts: %s\n" "$branch_controls_dir"
    .cpp-build/UIChecks --branch-controls-checks --render-preview "$branch_controls_dir/ui-checked.png"
    ;;
  key-split)
    fixture="$(mktemp -d "$PWD/.cpp-build/key-split.XXXXXX")"
    .cpp-build/UIChecks --key-split-checks --render-preview "$fixture/ui.png"
    ;;
  key-target-controls)
    key_target_dir="$(mktemp -d "$PWD/.cpp-build/key-target-controls.XXXXXX")"
    printf 'Key target control artifacts: %s\n' "$key_target_dir"
    .cpp-build/UIChecks --key-target-controls-checks --render-preview "$key_target_dir/ui-checked.png"
    ;;
  key-definition)
    key_definition_dir="$(mktemp -d "$PWD/.cpp-build/key-definition.XXXXXX")"
    printf 'Key definition artifacts: %s\n' "$key_definition_dir"
    .cpp-build/UIChecks --key-definition-checks --render-preview "$key_definition_dir/ui-checked.png"
    ;;
  mode-feedback)
    mode_dir="$(mktemp -d "$PWD/.cpp-build/mode-feedback.XXXXXX")"
    printf 'Mode feedback artifacts: %s\n' "$mode_dir"
    .cpp-build/UIChecks --mode-feedback-checks --render-preview "$mode_dir/ui-checked.png"
    ;;
  branch-workspace)
    branch_ui_dir="$(mktemp -d "$PWD/.cpp-build/branch-ui.XXXXXX")"
    printf 'Branch UI artifacts: %s\n' "$branch_ui_dir"
    .cpp-build/UIChecks --branch-workspace-checks --render-preview "$branch_ui_dir/ui-checked.png"
    ;;
  peak-protection)
    peak_ui_dir="$(mktemp -d "$PWD/.cpp-build/peak-ui.XXXXXX")"
    printf 'Peak UI artifacts: %s\n' "$peak_ui_dir"
    .cpp-build/UIChecks --peak-protection-checks --render-preview "$peak_ui_dir/ui-checked.png"
    ;;
  quick-tools)
    quick_check_dir="$(mktemp -d "$PWD/.cpp-build/quick-tools.XXXXXX")"
    printf 'Quick tools artifacts: %s\n' "$quick_check_dir"
    .cpp-build/UIChecks --quick-tools-checks --render-preview "$quick_check_dir/ui-checked.png"
    ;;
  undo-shortcuts)
    undo_check_dir="$(mktemp -d "$PWD/.cpp-build/undo-shortcuts.XXXXXX")"
    printf 'Undo shortcut artifacts: %s\n' "$undo_check_dir"
    .cpp-build/UIChecks --undo-shortcut-checks --render-preview "$undo_check_dir/ui-checked.png"
    ;;
  wave-scale)
    wave_check_dir="$(mktemp -d "$PWD/.cpp-build/wave-scale.XXXXXX")"
    printf 'Wave display artifacts: %s\n' "$wave_check_dir"
    .cpp-build/UIChecks --wave-scale-checks --render-preview "$wave_check_dir/ui-checked.png"
    ;;
  key-streaming)
    key_stream_dir="$(mktemp -d "$PWD/.cpp-build/key-streaming.XXXXXX")"
    printf 'Streaming check artifacts: %s\n' "$key_stream_dir"
    .cpp-build/UIChecks --key-streaming-checks "${@:2}" --render-preview "$key_stream_dir/ui-checked.png"
    ;;
  import)
    import_check_dir="$(mktemp -d "$PWD/.cpp-build/import-ui.XXXXXX")"
    printf "Focused import UI artifacts: %s\n" "$import_check_dir"
    DYLD_LIBRARY_PATH="$PWD/ThirdParty/lame/install/lib" .cpp-build/UIChecks --import-checks --import-fixtures "$2" --render-preview "$import_check_dir/ui-checked.png"
    ;;
  key-feedback)
    key_feedback_dir="$(mktemp -d "$PWD/.cpp-build/key-feedback.XXXXXX")"
    printf "Focused Key feedback artifacts: %s\n" "$key_feedback_dir"
    .cpp-build/UIChecks --key-feedback-checks "${@:2}" --render-preview "$key_feedback_dir/ui-checked.png"
    ;;
  key-workflow|key-ui)
    key_check_dir="$(mktemp -d "$PWD/.cpp-build/key-workflow.XXXXXX")"
    printf 'Focused check artifacts: %s\n' "$key_check_dir"
    key_flags=(--key-workflow-checks)
    if [[ "$check_scope" == key-ui ]]; then key_flags+=(--key-ui-only); fi
    .cpp-build/UIChecks "${key_flags[@]}" --render-preview "$key_check_dir/ui-checked.png"
    ;;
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
