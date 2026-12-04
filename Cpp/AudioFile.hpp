#pragma once
#include "Core.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <sys/stat.h>
namespace sk {
struct ImportFiles;
constexpr AudioFileTypeID oggContainer = 0x4f676753;
constexpr AudioFormatID vorbisCodec = 0x76726273;
struct Encoding {
    AudioFileTypeID container = kAudioFileWAVEType;
    AudioStreamBasicDescription format{};
    int bitRate = 0, bits = 24;
    bool variableMP3 = false;
    std::string extension() const;
    std::string label() const;
    static Encoding inspect(const std::filesystem::path &);
    static Encoding pcm(double rate, int channels, int bits = 24, bool floating = false,
                        bool aiff = false);
    static Encoding compressed(double rate, int channels, AudioFormatID codec);
};
struct Source {
    std::filesystem::path path;
    Encoding encoding;
    struct stat snapshot{};
    std::string encryptedFormat;
    std::shared_ptr<ImportFiles> importFiles;
    explicit Source(std::filesystem::path);
    Source(std::filesystem::path, Encoding, std::string encryptedFormat,
           std::shared_ptr<ImportFiles>);
    bool canOverwrite() const;
    std::string label() const;
    void assertUnchanged() const;
};
bool writableEncoding(const Encoding &);
Document readAudio(const std::filesystem::path &, const std::function<void(double)> &progress = {},
                   uint64_t maxPCMBytes = UINT64_MAX);
bool isOggFile(const std::filesystem::path &);
Encoding inspectVorbis(const std::filesystem::path &);
Document readVorbis(const std::filesystem::path &, const std::function<void(double)> &,
                    uint64_t maxPCMBytes);
void writeAudio(const Document &, const std::filesystem::path &, const Encoding &,
                const Source *overwrite = nullptr, bool exclusive = false);
std::vector<Encoding> copyFormats(const Document &, double outputRate = 0);
void writeCopy(const Document &, const std::filesystem::path &, const Encoding &);
Document exportClip(const Document &, Range, double pendingDB = 0, double gainFadeMS = 15);
} // namespace sk
