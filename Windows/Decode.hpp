#pragma once
#include "../Cpp/Core.hpp"
#include <array>
namespace sk {
struct DecodedPayload {
    std::filesystem::path path;
    std::string wrapper;
};
bool isOggFile(const std::filesystem::path &);
Document readVorbis(const std::filesystem::path &, const std::function<void(double)> &, uint64_t);
bool needsImportWorker(const std::filesystem::path &);
DecodedPayload decodeMusicFile(const std::filesystem::path &, const std::filesystem::path &,
                               const std::function<void(double)> &progress = {});
} // namespace sk
