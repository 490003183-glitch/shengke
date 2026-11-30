#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./scripts/build-plugin-worker.sh
xcrun clang++ -std=c++17 -O2 -fobjc-arc -mmacosx-version-min=14.0 \
  Cpp/BranchGraph.cpp Cpp/PluginProcess.mm Cpp/BranchChecks.mm -framework Foundation -o .cpp-build/BranchChecks
.cpp-build/BranchChecks
