#pragma once
#include "BranchJSON.hpp"
namespace sk {
struct PluginJobResult {
    NSDictionary *metadata;
    std::vector<float> audio;
};
PluginJobResult pluginJob(NSDictionary *request, const std::vector<float> &input = {},
                          const std::function<void(double)> &progress = {},
                          const std::function<bool()> &cancelled = {});
} // namespace sk
