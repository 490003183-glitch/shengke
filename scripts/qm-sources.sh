#!/bin/bash
# Sourced by the build/check scripts from the repository root.
QM_ROOT=ThirdParty/qm-dsp
QM_SOURCES=(
  "$QM_ROOT/dsp/keydetection/GetKeyMode.cpp"
  "$QM_ROOT/dsp/chromagram/Chromagram.cpp"
  "$QM_ROOT/dsp/chromagram/ConstantQ.cpp"
  "$QM_ROOT/dsp/rateconversion/Decimator.cpp"
  "$QM_ROOT/dsp/transforms/FFT.cpp"
  "$QM_ROOT/maths/MathUtilities.cpp"
  "$QM_ROOT/base/Pitch.cpp"
)
mkdir -p .cpp-build
xcrun clang -O2 -mmacosx-version-min=14.0 -Dkiss_fft_scalar=double -I"$QM_ROOT/ext/kissfft" -c "$QM_ROOT/ext/kissfft/kiss_fft.c" -o .cpp-build/kiss_fft.o
xcrun clang -O2 -mmacosx-version-min=14.0 -Dkiss_fft_scalar=double -I"$QM_ROOT/ext/kissfft" -c "$QM_ROOT/ext/kissfft/tools/kiss_fftr.c" -o .cpp-build/kiss_fftr.o
