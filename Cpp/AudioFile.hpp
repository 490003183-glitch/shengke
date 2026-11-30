#pragma once
#include "Core.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <sys/stat.h>
namespace sk {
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
    explicit Source(std::filesystem::path);
    void assertUnchanged() const;
};
Document readAudio(const std::filesystem::path &);
void writeAudio(const Document &, const std::filesystem::path &, const Encoding &,
                const Source *overwrite = nullptr, bool exclusive = false);
std::vector<Encoding> copyFormats(const Document &);
Document exportClip(const Document &, Range, double pendingDB = 0, double gainFadeMS = 15);
} // namespace sk
