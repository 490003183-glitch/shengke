#include "EncryptedAudio.hpp"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;

namespace sk {
ImportFiles::~ImportFiles() {
    if (!directory.empty()) {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
}
ImportedAudio importInWorker(const std::filesystem::path &path, const std::filesystem::path &worker,
                             const std::filesystem::path &temporaryRoot,
                             const std::function<void(double)> &progress,
                             const std::function<bool()> &cancelled) {
    auto cancel = [&] {
        if (cancelled && cancelled())
            throw ImportCancelled();
    };
    cancel();
    Source source(path, Encoding{}, "",
                  {}); // Snapshot the original before creating a child process.
    if (std::filesystem::is_symlink(temporaryRoot))
        throw std::runtime_error("导入缓存目录不能是符号链接。");
    std::filesystem::create_directories(temporaryRoot);
    if (chmod(temporaryRoot.c_str(), 0700))
        throw std::runtime_error("无法设置导入缓存权限。");
    std::string pattern = (temporaryRoot / "import-XXXXXX").string();
    std::vector<char> name(pattern.begin(), pattern.end());
    name.push_back(0);
    if (!mkdtemp(name.data()))
        throw std::runtime_error("无法创建导入临时目录。");
    auto files = std::make_shared<ImportFiles>();
    files->directory = name.data();
    struct Child {
        pid_t pid = 0;
        int reader = -1, writer = -1;
        ~Child() {
            if (pid > 0) {
                kill(pid, SIGKILL);
                while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
                }
            }
            if (reader >= 0)
                close(reader);
            if (writer >= 0)
                close(writer);
        }
    } child;
    int descriptors[2];
    if (pipe(descriptors))
        throw std::runtime_error("无法创建导入进程管道。");
    child.reader = descriptors[0];
    child.writer = descriptors[1];
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, child.writer, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, child.writer, STDERR_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addclose(&actions, child.reader);
    posix_spawn_file_actions_addclose(&actions, child.writer);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
    auto executable = worker.string(), original = source.path.string(),
         directory = files->directory.string();
    char *argv[] = {executable.data(), original.data(), directory.data(), nullptr};
    int error = posix_spawn(&child.pid, executable.c_str(), &actions, &attributes, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    if (error) {
        child.pid = 0;
        throw std::runtime_error("无法启动导入子进程：" + std::string(strerror(error)));
    }
    close(child.writer);
    child.writer = -1;
    fcntl(child.reader, F_SETFL, fcntl(child.reader, F_GETFL) | O_NONBLOCK);
    std::string pending, failure;
    int status = 0;
    auto drain = [&] {
        char buffer[1024];
        ssize_t count;
        while ((count = read(child.reader, buffer, sizeof(buffer))) > 0) {
            pending.append(buffer, size_t(count));
            if (pending.size() > 8192)
                throw std::runtime_error("导入子进程返回了无效数据。");
            size_t at;
            while ((at = pending.find('\n')) != std::string::npos) {
                auto line = pending.substr(0, at);
                pending.erase(0, at + 1);
                if (line.rfind("P ", 0) == 0) {
                    try {
                        int p = std::stoi(line.substr(2));
                        if (progress)
                            progress(std::clamp(p, 0, 100) / 100. * .98);
                    } catch (const std::invalid_argument &) {
                    }
                } else if (line.rfind("E ", 0) == 0)
                    failure = line.substr(2);
            }
        }
    };
    while (true) {
        cancel();
        drain();
        pid_t done = waitpid(child.pid, &status, WNOHANG);
        if (done == child.pid) {
            child.pid = 0;
            drain();
            break;
        }
        if (done < 0 && errno != EINTR)
            throw std::runtime_error("无法读取导入子进程状态。");
        pollfd pfd{child.reader, POLLIN, 0};
        poll(&pfd, 1, 30);
    }
    cancel();
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw std::runtime_error(
            failure.empty() ? "导入子进程异常退出，文件损坏或暂不支持此版本；当前编辑内容已保留。"
                            : failure);
    source.assertUnchanged();
    auto pcm = files->directory / "audio.pcm";
    std::ifstream input(pcm, std::ios::binary);
    ImportHeader header;
    input.read(reinterpret_cast<char *>(&header), sizeof(header));
    if (!input || std::memcmp(header.magic, "SKPCM001", 8) ||
        !std::isfinite(header.format.mSampleRate) || header.format.mSampleRate < 1000 ||
        header.format.mSampleRate > 768000 || header.format.mChannelsPerFrame < 1 ||
        header.format.mChannelsPerFrame > 2 || !header.frames ||
        header.frames > maxImportPCMBytes / (header.format.mChannelsPerFrame * sizeof(float)) ||
        header.wrapperLength > 256 || header.extensionLength > 10)
        throw std::runtime_error("导入子进程返回的音频信息无效。");
    uint64_t bytes = header.frames * header.format.mChannelsPerFrame * sizeof(float);
    if (std::filesystem::file_size(pcm) !=
        sizeof(header) + header.wrapperLength + header.extensionLength + bytes)
        throw std::runtime_error("文件损坏：导入缓存不完整。");
    std::string wrapper(header.wrapperLength, '\0'), extension(header.extensionLength, '\0');
    input.read(wrapper.data(), wrapper.size());
    input.read(extension.data(), extension.size());
    bool validExtension = false;
    for (auto ext : {".mp3", ".flac", ".ogg", ".wav", ".aiff", ".m4a", ".aac"})
        if (extension == ext)
            validExtension = true;
    if (!validExtension)
        throw std::runtime_error("导入子进程返回了未知音频格式。");
    std::vector<float> samples(size_t(bytes / sizeof(float)));
    for (size_t at = 0; at < samples.size();) {
        cancel();
        size_t n = std::min<size_t>(65536, samples.size() - at);
        input.read(reinterpret_cast<char *>(samples.data() + at), n * sizeof(float));
        if (!input || !std::all_of(samples.begin() + at, samples.begin() + at + n,
                                   [](float v) { return std::isfinite(v); }))
            throw std::runtime_error("文件损坏：导入缓存包含无效样本。");
        at += n;
        if (progress)
            progress(.98 + .02 * double(at) / samples.size());
    }
    source.encoding.container = header.container;
    source.encoding.format = header.format;
    source.encoding.bits = header.bits;
    source.encoding.bitRate = header.bitRate;
    source.encoding.variableMP3 = header.variableMP3 != 0;
    source.encryptedFormat = wrapper;
    files->decodedPath = files->directory / ("payload" + extension);
    source.importFiles = files;
    source.assertUnchanged();
    cancel();
    auto d = Document::from(header.format.mSampleRate, header.format.mChannelsPerFrame,
                            std::move(samples));
    std::filesystem::remove(pcm);
    return {std::move(d), std::move(source)};
}
} // namespace sk
