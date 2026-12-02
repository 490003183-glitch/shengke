#include "BranchJSON.hpp"
#include "PluginHost.hpp"
#include "PreviewWorker.hpp"
#import <AppKit/AppKit.h>
#include <cmath>
#include <fstream>

int main(int argc, const char **argv) {
    @autoreleasepool {
        if (argc != 2)
            return 2;
        NSString *directory = [NSString stringWithUTF8String:argv[1]];
        auto writeJSON = [&](NSString *file, id value) {
            NSError *error = nil;
            NSData *data = [NSJSONSerialization dataWithJSONObject:value options:0 error:&error];
            if (!data || ![data writeToFile:[directory stringByAppendingPathComponent:file]
                                    options:NSDataWritingAtomic
                                      error:&error])
                throw std::runtime_error("插件进程无法保存结果。");
        };
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        @try {
            try {
                NSData *data = [NSData
                    dataWithContentsOfFile:[directory
                                               stringByAppendingPathComponent:@"request.json"]];
                NSDictionary *request =
                    data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
                if (![request isKindOfClass:NSDictionary.class])
                    throw std::runtime_error("插件请求无效。");
                double rate = [request[@"rate"] doubleValue];
                int channels = [request[@"channels"] intValue];
                if (!std::isfinite(rate) || rate < 1000 || rate > 768000 || channels < 1 ||
                    channels > 2)
                    throw std::runtime_error("插件音频格式无效。");
                if ([request[@"operation"] isEqual:@"inspect"]) {
                    auto effects = sk::inspectHostedEffects(sk::effectFromJSON(request[@"effect"]),
                                                            rate, channels);
                    NSMutableArray *list = [NSMutableArray array];
                    for (auto &e : effects)
                        [list addObject:sk::effectJSON(e)];
                    writeJSON(@"result.json", @{@"effects" : list});
                } else if ([request[@"operation"] isEqual:@"edit"]) {
                    auto effect =
                        sk::editHostedEffect(sk::effectFromJSON(request[@"effect"]), rate, channels,
                                             [request[@"closeAfterSeconds"] doubleValue],
                                             sk::branchText(request[@"screenshot"]), sk::branchText(request[@"editorDirectory"]),request[@"placement"]);
                    writeJSON(@"result.json", @{@"effect" : sk::effectJSON(effect)});
                } else if ([request[@"operation"] isEqual:@"stream"]) {
                    sk::streamPreview(request, rate, channels);
                    writeJSON(@"result.json", @{});
                } else if ([request[@"operation"] isEqual:@"render"] ||
                           [request[@"operation"] isEqual:@"stems"]) {
                    int64_t frames = [request[@"frames"] longLongValue];
                    if (frames < 1 || frames > int64_t(1024) * 1024 * 1024 / channels / 4)
                        throw std::runtime_error("分路片段过大或为空。");
                    std::vector<float> source(size_t(frames) * channels);
                    std::ifstream input([[directory stringByAppendingPathComponent:@"input.f32"]
                                            fileSystemRepresentation],
                                        std::ios::binary);
                    input.read(reinterpret_cast<char *>(source.data()), source.size() * 4);
                    if (!input || input.peek() != EOF)
                        throw std::runtime_error("分路输入不完整。");
                    for (float v : source)
                        if (!std::isfinite(v))
                            throw std::runtime_error("分路输入无效。");
                    sk::BranchStems trackInputs;
                    for (int i=0; i<3; ++i) {
                        NSString *file = [directory stringByAppendingPathComponent:[NSString stringWithFormat:@"track%d.f32",i]];
                        if (![[NSFileManager defaultManager] fileExistsAtPath:file]) continue;
                        std::ifstream in(file.fileSystemRepresentation, std::ios::binary);
                        auto &v = trackInputs[i];
                        v.resize(source.size());
                        in.read(reinterpret_cast<char *>(v.data()), v.size()*sizeof(float));
                        if (!in || in.peek() != EOF) throw std::runtime_error("固化轨音频不完整。");
                    }
                    int percent = -1;
                    bool stems = [request[@"operation"] isEqual:@"stems"];
                    auto graph = sk::graphFromJSON(request[@"graph"]);
                    std::vector<float> mix;
                    for (int track = 0; track < (stems ? 3 : 1); ++track) {
                        auto g = graph;
                        if (stems) {
                            g.master.clear();
                            for (int i = 0; i < 3; ++i) {
                                g.tracks[i].mute = i != track;
                                g.tracks[i].solo = false;
                                g.tracks[i].gain = {};
                                g.tracks[i].faderDB = 0;
                            }
                        }
                        auto rendered = sk::renderBranches(
                            source, rate, channels, g, sk::createHostedProcessor, [&](double p) {
                                if (stems)
                                    p = (track + p) / 3.;
                                int current = int(p * 100);
                                if (current != percent) {
                                    percent = current;
                                    writeJSON(@"progress.json", @{@"progress" : @(p)});
                                }
                            }, {}, &trackInputs);
                        if (!stems) mix = std::move(rendered);
                        else mix.insert(mix.end(), rendered.begin(), rendered.end());
                    }
                    std::ofstream output([[directory stringByAppendingPathComponent:@"output.f32"]
                                             fileSystemRepresentation],
                                         std::ios::binary);
                    output.write(reinterpret_cast<const char *>(mix.data()), mix.size() * 4);
                    output.close();
                    if (!output)
                        throw std::runtime_error("分路结果写入失败。");
                    writeJSON(@"result.json", @{@"frames" : @(frames), @"channels" : @(channels)});
                } else
                    throw std::runtime_error("未知插件请求。");
                return 0;
            } catch (const std::exception &e) {
                writeJSON(@"result.json", @{@"error" : sk::branchString(e.what())});
                return 1;
            }
        } @catch (NSException *exception) {
            try {
                writeJSON(@"result.json", @{@"error" : exception.reason ?: @"插件异常"});
            } catch (...) {
            }
            return 1;
        }
    }
}
