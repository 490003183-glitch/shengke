#include "PluginProcess.hpp"
#include <cmath>
#include <fstream>
#include <signal.h>
#include <thread>

namespace sk {
PluginJobResult pluginJob(NSDictionary *request, const std::vector<float> &input,
                          const std::function<void(double)> &progress,
                          const std::function<bool()> &cancelled) {
    @autoreleasepool {
        auto check = [&] {
            if (cancelled && cancelled())
                throw std::runtime_error("分路处理已取消。");
        };
        check();
        NSString *directory = [NSTemporaryDirectory()
            stringByAppendingPathComponent:[@"shengke-plugin-"
                                               stringByAppendingString:NSUUID.UUID.UUIDString]];
        struct Cleanup {
            NSString *path;
            NSTask *task;
            ~Cleanup() {
                if (task.running) {
                    kill(task.processIdentifier, SIGKILL);
                    [task waitUntilExit];
                }
                [[NSFileManager defaultManager] removeItemAtPath:path error:nil];
            }
        } cleanup{directory, nil};
        NSError *error = nil;
        if (![[NSFileManager defaultManager] createDirectoryAtPath:directory
                                       withIntermediateDirectories:NO
                                                        attributes:@{
                                                            NSFilePosixPermissions : @0700
                                                        }
                                                             error:&error])
            throw std::runtime_error("无法创建插件临时目录。");
        NSData *json = [NSJSONSerialization dataWithJSONObject:request options:0 error:&error];
        if (!json || ![json writeToFile:[directory stringByAppendingPathComponent:@"request.json"]
                                options:NSDataWritingAtomic
                                  error:&error])
            throw std::runtime_error("无法写入插件配置。");
        if (!input.empty()) {
            std::ofstream f(
                [[directory stringByAppendingPathComponent:@"input.f32"] fileSystemRepresentation],
                std::ios::binary);
            f.write(reinterpret_cast<const char *>(input.data()), input.size() * 4);
            f.close();
            if (!f)
                throw std::runtime_error("无法准备分路音频。");
        }
        check();
        NSString *worker = [NSBundle.mainBundle.executablePath.stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"ShengkePlugin"];
        if (![[NSFileManager defaultManager] isExecutableFileAtPath:worker])
            worker = [[[NSFileManager defaultManager] currentDirectoryPath]
                stringByAppendingPathComponent:@".cpp-build/ShengkePlugin"];
        NSTask *task = [NSTask new];
        cleanup.task = task;
        task.executableURL = [NSURL fileURLWithPath:worker];
        task.arguments = @[ directory ];
        NSString *log = [directory stringByAppendingPathComponent:@"worker.log"];
        [[NSData data] writeToFile:log atomically:YES];
        NSFileHandle *handle = [NSFileHandle fileHandleForWritingAtPath:log];
        task.standardOutput = task.standardError = handle;
        task.standardInput = [NSFileHandle fileHandleWithNullDevice];
        if (![task launchAndReturnError:&error])
            throw std::runtime_error("无法启动插件进程：" + branchText(error.localizedDescription));
        auto started = std::chrono::steady_clock::now();
        double timeout = [request[@"operation"] isEqual:@"inspect"] ? 120
                         : [request[@"operation"] isEqual:@"edit"]  ? 86400
                                                                    : 1800;
        while (task.running) {
            check();
            if (std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() >
                timeout)
                throw std::runtime_error("插件没有及时响应，当前音频已保留。");
            if (progress) {
                NSData *d = [NSData
                    dataWithContentsOfFile:[directory
                                               stringByAppendingPathComponent:@"progress.json"]];
                NSDictionary *p =
                    d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
                if (p)
                    progress(std::clamp([p[@"progress"] doubleValue], 0., 1.));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        [handle closeFile];
        check();
        NSData *data = [NSData
            dataWithContentsOfFile:[directory stringByAppendingPathComponent:@"result.json"]];
        NSDictionary *result =
            data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        if (![result isKindOfClass:NSDictionary.class] || task.terminationStatus ||
            result[@"error"])
            throw std::runtime_error(result[@"error"] ? branchText(result[@"error"])
                                                      : "插件进程异常退出，当前音频已保留。");
        PluginJobResult output{result, {}};
        if ([request[@"operation"] isEqual:@"render"] || [request[@"operation"] isEqual:@"stems"]) {
            auto path = [directory stringByAppendingPathComponent:@"output.f32"];
            NSDictionary *attrs = [[NSFileManager defaultManager] attributesOfItemAtPath:path
                                                                                   error:nil];
            size_t samples = input.size() * ([request[@"operation"] isEqual:@"stems"] ? 3 : 1);
            if ([attrs fileSize] != samples * 4)
                throw std::runtime_error("插件结果帧数不匹配。");
            output.audio.resize(samples);
            std::ifstream f(path.fileSystemRepresentation, std::ios::binary);
            f.read(reinterpret_cast<char *>(output.audio.data()), output.audio.size() * 4);
            if (!f)
                throw std::runtime_error("插件结果读取失败。");
            for (float v : output.audio)
                if (!std::isfinite(v))
                    throw std::runtime_error("插件结果包含无效音频。");
        }
        check();
        return output;
    }
}
} // namespace sk
