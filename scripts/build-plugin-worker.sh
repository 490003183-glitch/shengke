#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .cpp-build
xcrun clang++ -std=c++17 -O2 -fobjc-arc -mmacosx-version-min=14.0 \
  Cpp/BranchGraph.cpp Cpp/PluginHost.mm Cpp/PluginWorker.mm \
  ThirdParty/vst3/pluginterfaces/base/funknown.cpp ThirdParty/vst3/pluginterfaces/base/ustring.cpp \
  -IThirdParty/vst3 -framework AppKit -framework AudioToolbox -framework CoreAudio -framework CoreAudioKit \
  -o .cpp-build/ShengkePlugin
