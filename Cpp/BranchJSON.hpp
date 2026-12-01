#pragma once
#include "BranchGraph.hpp"
#import <Foundation/Foundation.h>
#include <stdexcept>
namespace sk {
inline NSString *branchString(const std::string &s) {
    return [NSString stringWithUTF8String:s.c_str()] ?: @"";
}
inline std::string branchText(id s) {
    return [s isKindOfClass:NSString.class] ? std::string([s UTF8String]) : "";
}
inline NSDictionary *curveJSON(const AutomationCurve &c) {
    NSMutableArray *points = [NSMutableArray array];
    for (auto &p : c.points)
        [points addObject:@[ @(p.frame), @(p.value) ]];
    return @{@"value" : @(c.value), @"points" : points};
}
inline AutomationCurve curveFromJSON(NSDictionary *d) {
    AutomationCurve c;
    c.value = [d[@"value"] doubleValue];
    for (NSArray *p in d[@"points"])
        if ([p isKindOfClass:NSArray.class] && p.count == 2)
            c.put([p[0] longLongValue], [p[1] doubleValue]);
    return c;
}
inline NSDictionary *effectJSON(const HostedEffect &e) {
    NSMutableArray *parameters = [NSMutableArray array];
    for (auto &p : e.parameters)
        [parameters addObject:@{
            @"id" : @(p.id),
            @"name" : branchString(p.name),
            @"unit" : branchString(p.unit),
            @"min" : @(p.minimum),
            @"max" : @(p.maximum),
            @"discrete" : @(p.discrete),
            @"automatable" : @(p.automatable),
            @"curve" : curveJSON(p.curve)
        }];
    return @{
        @"format" : branchString(e.format),
        @"path" : branchString(e.path),
        @"identifier" : branchString(e.identifier),
        @"name" : branchString(e.name),
        @"bypass" : @(e.bypass),
        @"state" : branchString(e.state),
        @"controllerState" : branchString(e.controllerState),
        @"parameters" : parameters
    };
}
inline HostedEffect effectFromJSON(NSDictionary *d) {
    HostedEffect e;
    e.format = branchText(d[@"format"]);
    e.path = branchText(d[@"path"]);
    e.identifier = branchText(d[@"identifier"]);
    e.name = branchText(d[@"name"]);
    e.bypass = [d[@"bypass"] boolValue];
    e.state = branchText(d[@"state"]);
    e.controllerState = branchText(d[@"controllerState"]);
    for (NSDictionary *p in d[@"parameters"]) {
        EffectParameter v;
        v.id = [p[@"id"] unsignedIntValue];
        v.name = branchText(p[@"name"]);
        v.unit = branchText(p[@"unit"]);
        v.minimum = [p[@"min"] doubleValue];
        v.maximum = [p[@"max"] doubleValue];
        v.discrete = [p[@"discrete"] boolValue];
        v.automatable = [p[@"automatable"] boolValue];
        v.curve = curveFromJSON(p[@"curve"]);
        e.parameters.push_back(v);
    }
    return e;
}
inline NSDictionary *graphJSON(const BranchGraph &g) {
    NSMutableArray *tracks = [NSMutableArray array];
    for (auto &t : g.tracks) {
        NSMutableArray *fx = [NSMutableArray array];
        for (auto &e : t.effects)
            [fx addObject:effectJSON(e)];
        [tracks addObject:@{
            @"mute" : @(t.mute),
            @"solo" : @(t.solo),
            @"faderDB" : @(t.faderDB),
            @"gain" : curveJSON(t.gain),
            @"effects" : fx
        }];
    }
    return @{@"version" : @4, @"tracks" : tracks};
}
inline BranchGraph graphFromJSON(NSDictionary *d) {
    BranchGraph g;
    NSArray *tracks = d[@"tracks"];
    if (tracks.count != 3)
        throw std::runtime_error("分路必须包含三轨。");
    for (int i = 0; i < 3; ++i) {
        NSDictionary *t = tracks[i];
        g.tracks[i].mute = [t[@"mute"] boolValue];
        g.tracks[i].solo = [t[@"solo"] boolValue];
        g.tracks[i].gain = curveFromJSON(t[@"gain"]);
        g.tracks[i].faderDB = [t[@"faderDB"] doubleValue];
        for (NSDictionary *e in t[@"effects"])
            g.tracks[i].effects.push_back(effectFromJSON(e));
    }
    return g;
}
} // namespace sk
