#pragma once
#import <Foundation/Foundation.h>
#include "BranchGraph.hpp"
namespace sk {
std::unique_ptr<HostedProcessor> createHostedProcessor(const HostedEffect &, double, int);
std::vector<HostedEffect> inspectHostedEffects(const HostedEffect &, double, int);
HostedEffect editHostedEffect(const HostedEffect &, double, int, double closeAfterSeconds = 0,
                              const std::string &screenshot = {}, const std::string &editorDirectory = {}, NSDictionary *placement = nil);
} // namespace sk
