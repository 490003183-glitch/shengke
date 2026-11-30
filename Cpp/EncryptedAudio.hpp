#pragma once
#include "AudioFile.hpp"

namespace sk {
bool encryptedExtension(const std::filesystem::path &);
bool needsImportWorker(const std::filesystem::path &);
struct ImportFiles {
    std::filesystem::path directory, decodedPath;
    ~ImportFiles();
};
struct DecodedPayload {
    std::filesystem::path path;
    std::string wrapper;
};
DecodedPayload decodeMusicFile(const std::filesystem::path &,
                               const std::filesystem::path &directory,
                               const std::function<void(double)> &progress = {});
struct ImportedAudio {
    Document audio;
    Source source;
};
struct ImportCancelled : std::runtime_error {
    ImportCancelled() : std::runtime_error("导入已取消") {}
};
ImportedAudio importInWorker(const std::filesystem::path &source,
                             const std::filesystem::path &worker,
                             const std::filesystem::path &temporaryRoot,
                             const std::function<void(double)> &progress,
                             const std::function<bool()> &cancelled);
int importWorkerMain(int argc, const char **argv);
// Local IPC only. Both executables are built together for the same architecture.
struct ImportHeader {
    char magic[8] = {'S', 'K', 'P', 'C', 'M', '0', '0', '1'};
    AudioStreamBasicDescription format{};
    uint32_t container = 0;
    int32_t bitRate = 0, bits = 0;
    uint32_t variableMP3 = 0, wrapperLength = 0, extensionLength = 0;
    uint64_t frames = 0;
};
constexpr uint64_t maxImportPCMBytes = uint64_t(2) * 1024 * 1024 * 1024;
} // namespace sk
