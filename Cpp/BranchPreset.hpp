#pragma once
#include "BranchJSON.hpp"
#include <algorithm>
#include <cmath>

namespace sk {
// Presets contain static mix settings only. Timeline automation belongs to the open audio.
inline NSDictionary *branchPresetJSON(const BranchGraph &graph, int64_t, double) {
    NSMutableArray *tracks = [NSMutableArray array];
    for (const auto &t : graph.tracks) {
        NSMutableArray *effects = [NSMutableArray array];
        for (auto e : t.effects) {
            NSMutableDictionary *fx = [effectJSON(e) mutableCopy];
            NSMutableArray *params = [NSMutableArray array];
            for (NSDictionary *p in fx[@"parameters"]) {
                NSMutableDictionary *param = [p mutableCopy];
                param[@"value"] = param[@"curve"][@"value"];
                [param removeObjectForKey:@"curve"];
                [params addObject:param];
            }
            fx[@"parameters"] = params;
            [effects addObject:fx];
        }
        [tracks addObject:@{
            @"mute" : @(t.mute),
            @"solo" : @(t.solo),
            @"faderDB" : @(t.faderDB),
            @"effects" : effects
        }];
    }
    return @{
        @"format" : @"shengke.branch-preset",
        @"version" : @2,
        @"graph" : @{@"version" : @4, @"tracks" : tracks}
    };
}
inline BranchGraph branchPresetFromJSON(id value, int64_t frames) {
    auto invalid = [] { throw std::runtime_error("分路预制损坏或版本不受支持，当前设置未改变。"); };
    if (![value isKindOfClass:NSDictionary.class])
        invalid();
    NSDictionary *d = value;
    if (![d[@"format"] isEqual:@"shengke.branch-preset"] ||
        ![d[@"version"] isKindOfClass:NSNumber.class] ||
        ([d[@"version"] intValue] != 1 && [d[@"version"] intValue] != 2) || frames < 1)
        invalid();
    bool modern = [d[@"version"] intValue] == 2;
    int64_t oldFrames = modern ? 1 : [d[@"frames"] longLongValue];
    if (oldFrames < 1 || oldFrames > INT64_C(1000000000000))
        invalid();
    NSDictionary *graph = d[@"graph"];
    if (![graph isKindOfClass:NSDictionary.class] ||
        ![graph[@"version"] isKindOfClass:NSNumber.class] ||
        ([graph[@"version"] intValue] < 2 || [graph[@"version"] intValue] > 4))
        invalid();
    // Expand static v2 values into the internal worker graph, without adding time nodes.
    if (modern) {
        if (![graph[@"tracks"] isKindOfClass:NSArray.class])
            invalid();
        NSMutableDictionary *expanded = [graph mutableCopy];
        NSMutableArray *rows = [NSMutableArray array];
        for (id raw in graph[@"tracks"]) {
            if (![raw isKindOfClass:NSDictionary.class] ||
                ![raw[@"effects"] isKindOfClass:NSArray.class] || raw[@"gain"])
                invalid();
            NSMutableDictionary *row = [raw mutableCopy];
            row[@"gain"] = @{@"value" : @0, @"points" : @[]};
            NSMutableArray *effects = [NSMutableArray array];
            for (id rawEffect in raw[@"effects"]) {
                if (![rawEffect isKindOfClass:NSDictionary.class] ||
                    ![rawEffect[@"parameters"] isKindOfClass:NSArray.class])
                    invalid();
                NSMutableDictionary *fx = [rawEffect mutableCopy];
                NSMutableArray *params = [NSMutableArray array];
                for (id rawParam in rawEffect[@"parameters"]) {
                    if (![rawParam isKindOfClass:NSDictionary.class] ||
                        ![rawParam[@"value"] isKindOfClass:NSNumber.class] || rawParam[@"curve"])
                        invalid();
                    NSMutableDictionary *param = [rawParam mutableCopy];
                    param[@"curve"] = @{@"value" : rawParam[@"value"], @"points" : @[]};
                    [params addObject:param];
                }
                fx[@"parameters"] = params;
                [effects addObject:fx];
            }
            row[@"effects"] = effects;
            [rows addObject:row];
        }
        expanded[@"tracks"] = rows;
        graph = expanded;
    }
    NSArray *tracks = graph[@"tracks"];
    if (![tracks isKindOfClass:NSArray.class] || tracks.count != 3)
        invalid();
    auto number = [&](id v) {
        if (![v isKindOfClass:NSNumber.class] || !std::isfinite([v doubleValue]))
            invalid();
        return [v doubleValue];
    };
    auto curve = [&](id c, double lo, double hi) {
        if (![c isKindOfClass:NSDictionary.class])
            invalid();
        double base = number(c[@"value"]);
        if (base < lo || base > hi)
            invalid();
        id points = c[@"points"];
        if (![points isKindOfClass:NSArray.class] || [points count] > 100000)
            invalid();
        int64_t previous = -1;
        for (id p in points) {
            if (![p isKindOfClass:NSArray.class] || [p count] != 2)
                invalid();
            double f = number(p[0]), v = number(p[1]);
            if (f != std::floor(f) || f <= previous || f < 0 || f >= oldFrames || v < lo || v > hi)
                invalid();
            previous = int64_t(f);
        }
    };
    for (NSUInteger i = 0; i < 3; ++i) {
        id track = tracks[i];
        if (![track isKindOfClass:NSDictionary.class])
            invalid();
        number(track[@"mute"]);
        number(track[@"solo"]);
        curve(track[@"gain"], branchSilenceDB, 18);
        if (modern || track[@"faderDB"]) {
            double fader = number(track[@"faderDB"]);
            if (fader < branchSilenceDB || fader > 18)
                invalid();
        }
        id effects = track[@"effects"];
        if (![effects isKindOfClass:NSArray.class] || [effects count] > 64 ||
            (i == 0 && [effects count]))
            invalid();
        for (id effect in effects) {
            if (![effect isKindOfClass:NSDictionary.class])
                invalid();
            for (NSString *key in @[ @"format", @"path", @"identifier", @"name" ])
                if (![effect[key] isKindOfClass:NSString.class])
                    invalid();
            if (![effect[@"format"] isEqual:@"AU"] && ![effect[@"format"] isEqual:@"VST3"])
                invalid();
            number(effect[@"bypass"]);
            for (NSString *key in @[ @"state", @"controllerState" ]) {
                id s = effect[key];
                if (!s)
                    continue;
                if (![s isKindOfClass:NSString.class] || [s length] > 96 * 1024 * 1024)
                    invalid();
                if ([s length] && ![[NSData alloc] initWithBase64EncodedString:s options:0])
                    invalid();
            }
            id parameters = effect[@"parameters"];
            if (![parameters isKindOfClass:NSArray.class] || [parameters count] > 100000)
                invalid();
            for (id p in parameters) {
                if (![p isKindOfClass:NSDictionary.class])
                    invalid();
                number(p[@"id"]);
                double lo = number(p[@"min"]), hi = number(p[@"max"]);
                if (lo >= hi)
                    invalid();
                curve(p[@"curve"], lo, hi);
            }
        }
    }
    auto result = graphFromJSON(graph);
    for (auto &t : result.tracks) {
        if (!modern)
            t.faderDB = t.gain.value;
        t.gain = {};
        for (auto &e : t.effects)
            for (auto &p : e.parameters)
                p.curve.points.clear();
    }
    return result;
}
// Loading a preset does not import, scale or erase current song automation. A plugin
// lane survives only when the same insert occupies the same slot with the same parameter ID.
inline BranchGraph applyBranchPreset(BranchGraph preset, const BranchGraph &current) {
    for (int i = 0; i < 3; ++i) {
        auto &to = preset.tracks[i];
        const auto &from = current.tracks[i];
        to.gain = from.gain;
        for (size_t e = 0; e < std::min(to.effects.size(), from.effects.size()); ++e) {
            auto &fx = to.effects[e];
            const auto &old = from.effects[e];
            if (fx.format != old.format || fx.identifier != old.identifier || fx.path != old.path)
                continue;
            for (auto &p : fx.parameters)
                for (const auto &q : old.parameters)
                    if (p.id == q.id && p.minimum == q.minimum && p.maximum == q.maximum)
                        p.curve.points = q.curve.points;
        }
    }
    return preset;
}
} // namespace sk
