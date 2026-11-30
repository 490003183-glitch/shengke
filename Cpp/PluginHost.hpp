#pragma once
#include "BranchGraph.hpp"
namespace sk {
std::unique_ptr<HostedProcessor> createHostedProcessor(const HostedEffect &, double, int);
std::vector<HostedEffect> inspectHostedEffects(const HostedEffect &, double, int);
} // namespace sk
