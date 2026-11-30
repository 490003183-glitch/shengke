#include "PeakProtection.hpp"
#include <iostream>
int main() {
    sk::OversampledPitchLimiter limiter(48000, 2);
    std::vector<float> input(8192 * 2);
    for (size_t f = 0; f < 8192; ++f)
        input[f * 2] = input[f * 2 + 1] = (f % 4 < 2 ? 1 : -1) * 3.3e38f;
    try {
        auto output = limiter.process(input);
        for (float x : output)
            if (!std::isfinite(x))
                return 2;
    } catch (const std::exception &) {
        std::cout << "PASS non-finite intermediate output is rejected before commit\n";
        return 0;
    }
    std::cerr << "FAIL fixture did not exercise intermediate overflow\n";
    return 1;
}
