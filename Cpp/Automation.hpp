#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace sk {
struct AutomationPoint {
    int64_t frame = 0;
    double value = 0;
};
struct AutomationCurve {
    double value = 0;
    std::vector<AutomationPoint> points;
    double at(int64_t frame) const;
    void put(int64_t frame, double value);
};
constexpr double branchSilenceDB = -96;
inline double AutomationCurve::at(int64_t frame) const {
    if (points.empty())
        return value;
    auto hi = std::upper_bound(points.begin(), points.end(), frame,
                               [](int64_t f, const auto &p) { return f < p.frame; });
    if (hi == points.begin())
        return hi->value;
    if (hi == points.end())
        return points.back().value;
    const auto &a = *(hi - 1);
    return a.value + (hi->value - a.value) * double(frame - a.frame) / (hi->frame - a.frame);
}
inline void AutomationCurve::put(int64_t frame, double v) {
    if (frame < 0 || !std::isfinite(v))
        throw std::runtime_error("自动化节点无效。");
    auto it = std::lower_bound(points.begin(), points.end(), frame,
                               [](const auto &p, int64_t f) { return p.frame < f; });
    if (it != points.end() && it->frame == frame)
        it->value = v;
    else
        points.insert(it, {frame, v});
}
inline double branchGain(double db) {
    return db <= branchSilenceDB ? 0 : std::pow(10., std::min(18., db) / 20);
}
inline double branchGainPosition(double db) {
    return db <= 0 ? .5 * (std::clamp(db, branchSilenceDB, 0.) - branchSilenceDB) / -branchSilenceDB
                   : .5 + .5 * std::clamp(db, 0., 18.) / 18.;
}
inline double branchGainAtPosition(double p) {
    p = std::clamp(p, 0., 1.);
    return p <= .5 ? branchSilenceDB * (1 - 2 * p) : (p - .5) * 36;
}
// Position is independent of automation values. Match the slope at unity and
// reserve most of the lower travel for the attenuation used when mixing.
constexpr double branchFaderMaxDB = 12;
inline double faderPosition(double db) {
    if (db >= 0) return .5 + .5 * std::min(db, branchFaderMaxDB) / branchFaderMaxDB;
    const double floor = std::exp(branchSilenceDB / branchFaderMaxDB);
    return .5 * (std::exp(std::max(db, branchSilenceDB) / branchFaderMaxDB) - floor) / (1 - floor);
}
inline double faderDBAtPosition(double position) {
    position = std::clamp(position, 0., 1.);
    if (position >= .5) return (2 * position - 1) * branchFaderMaxDB;
    if (position == 0) return branchSilenceDB;
    const double floor = std::exp(branchSilenceDB / branchFaderMaxDB);
    return branchFaderMaxDB * std::log(floor + 2 * position * (1 - floor));
}
inline double curveGain(double db) {
    double v = branchGain(db);
    return db > branchSilenceDB && db < -90 ? v * (db - branchSilenceDB) / 6 : v;
}
} // namespace sk
