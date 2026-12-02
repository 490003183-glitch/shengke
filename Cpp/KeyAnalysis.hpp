#pragma once
#include "Core.hpp"

namespace sk {
std::string keyName(MusicalKey);
std::string numberedKey(MusicalKey);
MusicalKey parseKey(const std::string &);
int keyShift(MusicalKey source, MusicalKey target);
KeyTarget parseKeyTarget(const std::string &);
std::string keyTargetText(KeyTarget);
double targetShift(MusicalKey, KeyTarget);
void setKeyTarget(Document &, uint64_t id, KeyTarget);
void deleteKeyRegion(Document &, uint64_t id);
void validateKeyParameters(KeyParameters);
KeyMap analyseKeys(const Document &, KeyParameters,
                   const std::function<void(double)> &progress = {},
                   const std::function<bool()> &cancelled = {});
KeyMap preserveConfirmed(KeyMap automatic, const KeyMap &current, Frame frames);
KeyMap replaceKeyRange(const KeyMap &, Range removed, Frame inserted);
KeyMap cropKeyMap(const KeyMap &, Range);
void confirmKeyRegion(Document &, uint64_t id, MusicalKey, Range);
uint64_t createKeyRegion(Document &, MusicalKey, Range);
KeyRegion splitKeyRegion(Document &, uint64_t id, Frame at);
bool moveSharedKeyBoundary(Document &, uint64_t leftID, Frame frame);
Frame clampKeyBoundary(const Document &, uint64_t id, Frame frame, bool right);
bool moveKeyBoundary(Document &, uint64_t id, Frame frame, bool right);
MusicalKey dominantKey(const KeyMap &, Range);
struct PitchOperation {
    Range range;
    double semitones;
};
std::vector<PitchOperation> pendingKeyPlan(const Document &);
std::vector<PitchOperation> allowedPitchPlan(const Document &, const std::vector<PitchOperation> &);
std::vector<PitchOperation> uniformKeyPlan(Range, MusicalKey source, MusicalKey target);
std::vector<PitchOperation> normalizeKeyPlan(const Document &, Range, MusicalKey target);
Document transposePlan(const Document &, const std::vector<PitchOperation> &,
                       const std::function<bool()> &cancelled = {}, Frame previewEnd = -1);
} // namespace sk
