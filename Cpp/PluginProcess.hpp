#pragma once
#include "BranchJSON.hpp"
namespace sk {
struct PluginJobResult {
    NSDictionary *metadata;
    std::vector<float> audio;
};
PluginJobResult pluginJob(NSDictionary *request, const std::vector<float> &input = {},
                          const std::function<void(double)> &progress = {},
                          const std::function<bool()> &cancelled = {},
                          const std::function<void(int)> &stream = {}, const BranchStems *trackInputs = nullptr);
bool pluginJobsStopping();
void finishPluginJobs();
} // namespace sk
