#pragma once
#include "Core.hpp"

namespace sk {
// Duration-preserving, linked-channel pitch shift. Cancellation leaves the source untouched.
Document transpose(const Document &, Range, double semitones,
                   const std::function<bool()> &cancelled = {});
} // namespace sk
