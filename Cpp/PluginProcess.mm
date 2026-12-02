#include "PluginProcess.hpp"
#include <atomic>
#include <cmath>
#include <mutex>
#include <condition_variable>
#include <fstream>
#include <signal.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <thread>

namespace sk {
// Quit waits only for this process's private plugin directories and workers.
static std::mutex jobsMutex;
static std::condition_variable jobsChanged;
static int jobsInFlight = 0;
static std::atomic<bool> shuttingDown{false};
bool pluginJobsStopping() { return shuttingDown.load(); }
void finishPluginJobs() {
    std::unique_lock<std::mutex> lock(jobsMutex);
    shuttingDown = true;
    jobsChanged.wait(lock, [] { return jobsInFlight == 0; });
}
struct RunningJob {
    RunningJob() {
        std::lock_guard<std::mutex> lock(jobsMutex);
        if (shuttingDown) throw std::runtime_error("声刻正在退出。");
        ++jobsInFlight;
    }
    ~RunningJob() {
        std::lock_guard<std::mutex> lock(jobsMutex);
        --jobsInFlight; jobsChanged.notify_all();
    }
};
PluginJobResult pluginJob(NSDictionary *request, const std::vector<float> &input,
                          const std::function<void(double)> &progress,
                          const std::function<bool()> &cancelled, const std::function<void(int)> &stream, const BranchStems *trackInputs) {
    RunningJob registered;
    @autoreleasepool {
        auto check = [&] {
            if (shuttingDown || (cancelled && cancelled()))
                throw std::runtime_error("分路处理已取消。");
        };
        check();
        NSString *jobName = [NSString stringWithFormat:@"shengke-plugin-%d-%@",
                             NSProcessInfo.processInfo.processIdentifier, NSUUID.UUID.UUIDString];
        NSString *directory = [NSTemporaryDirectory() stringByAppendingPathComponent:jobName];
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
        auto writeSamples = [&](NSString *file, const std::vector<float> &samples) {
            if (samples.empty()) return;
            std::ofstream out([[directory stringByAppendingPathComponent:file] fileSystemRepresentation], std::ios::binary);
            for (size_t i = 0; i < samples.size();) {
                check();
                size_t count = std::min<size_t>(262144, samples.size() - i);
                out.write(reinterpret_cast<const char *>(samples.data()+i), count*sizeof(float));
                if (!out) throw std::runtime_error("无法准备分路音频。");
                i += count;
            }
            out.close();
            if (!out) throw std::runtime_error("无法准备分路音频。");
        };
        writeSamples(@"input.f32", input);
        if (trackInputs)
            for (int i=0;i<3;++i)
                writeSamples([NSString stringWithFormat:@"track%d.f32",i], (*trackInputs)[i]);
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
        NSFileHandle *parentSocket = nil, *childSocket = nil;
        if (stream) {
            int pair[2];
            if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair))
                throw std::runtime_error("无法创建试听连接。");
            for (int fd : pair) {
                int on = 1;
                setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
                fcntl(fd, F_SETFD, FD_CLOEXEC);
            }
            parentSocket = [[NSFileHandle alloc] initWithFileDescriptor:pair[0] closeOnDealloc:YES];
            childSocket = [[NSFileHandle alloc] initWithFileDescriptor:pair[1] closeOnDealloc:YES];
            task.standardInput = childSocket;
        }
        if (![task launchAndReturnError:&error])
            throw std::runtime_error("无法启动插件进程：" + branchText(error.localizedDescription));
        [childSocket closeFile];
        if (stream) {
            try {
                stream(parentSocket.fileDescriptor);
            } catch (const std::exception &) {
                NSDictionary *failure = [NSJSONSerialization JSONObjectWithData:
                    [NSData dataWithContentsOfFile:[directory stringByAppendingPathComponent:@"result.json"]] ?: [NSData data]
                    options:0 error:nil];
                if (failure[@"error"]) throw std::runtime_error(branchText(failure[@"error"]));
                throw;
            }
            [parentSocket closeFile];
        }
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
