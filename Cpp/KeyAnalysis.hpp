#pragma once
#include "Core.hpp"

namespace sk {
std::string keyName(MusicalKey);
std::string numberedKey(MusicalKey);
MusicalKey parseKey(const std::string &);
int keyShift(MusicalKey source, MusicalKey target);
void validateKeyParameters(KeyParameters);
KeyMap analyseKeys(const Document &, KeyParameters,
                   const std::function<void(double)> &progress = {},
                   const std::function<bool()> &cancelled = {});
KeyMap preserveConfirmed(KeyMap automatic, const KeyMap &current, Frame frames);
KeyMap replaceKeyRange(const KeyMap &, Range removed, Frame inserted);
KeyMap cropKeyMap(const KeyMap &, Range);
void confirmKeyRegion(Document &, uint64_t id, MusicalKey, Range);
bool moveSharedKeyBoundary(Document &, uint64_t leftID, Frame frame);
MusicalKey dominantKey(const KeyMap &, Range);
struct PitchOperation {
    Range range;
    double semitones;
};
std::vector<PitchOperation> uniformKeyPlan(Range, MusicalKey source, MusicalKey target);
std::vector<PitchOperation> normalizeKeyPlan(const Document &, Range, MusicalKey target);
Document transposePlan(const Document &, const std::vector<PitchOperation> &,
                       const std::function<bool()> &cancelled = {}, Frame previewEnd = -1);
} // namespace sk
