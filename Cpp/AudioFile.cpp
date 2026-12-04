#include "AudioFile.hpp"
#include "EncryptedAudio.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <lame/lame.h>
#include <unistd.h>

namespace sk {
static void check(OSStatus code, const char *action) {
    if (code)
        throw std::runtime_error(std::string(action) + "（" + std::to_string(code) + "）");
}
struct URL {
    CFURLRef value;
    explicit URL(const std::filesystem::path &p) {
        auto s = p.string();
        value = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8 *)s.data(), s.size(),
                                                        false);
        if (!value)
            throw std::runtime_error("文件路径无效。");
    }
    ~URL() {
        CFRelease(value);
    }
};
struct AudioHandle {
    AudioFileID value = nullptr;
    ~AudioHandle() {
        if (value)
            AudioFileClose(value);
    }
};
struct ExtHandle {
    ExtAudioFileRef value = nullptr;
    ~ExtHandle() {
        if (value)
            ExtAudioFileDispose(value);
    }
    void close() {
        if (value) {
            auto v = value;
            value = nullptr;
            check(ExtAudioFileDispose(v), "完成音频写入失败");
        }
    }
};
struct Converter {
    AudioConverterRef value = nullptr;
    ~Converter() {
        if (value)
            AudioConverterDispose(value);
    }
};
static AudioStreamBasicDescription floatFormat(double rate, int channels) {
    AudioStreamBasicDescription f{};
    f.mSampleRate = rate;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    f.mBytesPerPacket = f.mBytesPerFrame = channels * 4;
    f.mFramesPerPacket = 1;
    f.mChannelsPerFrame = channels;
    f.mBitsPerChannel = 32;
    return f;
}
std::string Encoding::extension() const {
    switch (container) {
    case oggContainer:
        return "ogg";
    case kAudioFileWAVEType:
        return "wav";
    case kAudioFileAIFFType:
        return "aiff";
    case kAudioFileAIFCType:
        return "aifc";
    case kAudioFileM4AType:
        return "m4a";
    case kAudioFileMP3Type:
        return "mp3";
    case kAudioFileFLACType:
        return "flac";
    case kAudioFileAAC_ADTSType:
        return "aac";
    case kAudioFileMPEG4Type:
        return "mp4";
    default:
        return "caf";
    }
}
std::string Encoding::label() const {
    if (container == oggContainer)
        return "Ogg Vorbis";
    std::string e = extension();
    for (char &c : e)
        c = toupper(c);
    if (format.mFormatID == kAudioFormatLinearPCM)
        return e + " · " + std::to_string(bits) + "-bit" +
               ((format.mFormatFlags & kAudioFormatFlagIsFloat) ? " float" : "");
    if (format.mFormatID == kAudioFormatAppleLossless)
        return "ALAC · M4A " + std::to_string(bits) + "-bit";
    if (format.mFormatID == kAudioFormatFLAC)
        return "FLAC · " + std::to_string(bits) + "-bit";
    return e + " · " + std::to_string(bitRate / 1000) + " kbps" + (variableMP3 ? " VBR" : "");
}
Encoding Encoding::pcm(double rate, int ch, int bits, bool floating, bool aiff) {
    Encoding e;
    e.container = aiff ? kAudioFileAIFFType : kAudioFileWAVEType;
    e.bits = bits;
    e.format.mSampleRate = rate;
    e.format.mFormatID = kAudioFormatLinearPCM;
    e.format.mChannelsPerFrame = ch;
    e.format.mBitsPerChannel = bits;
    e.format.mFramesPerPacket = 1;
    e.format.mBytesPerFrame = e.format.mBytesPerPacket = ch * ((bits + 7) / 8);
    e.format.mFormatFlags = kAudioFormatFlagIsPacked |
                            (floating              ? kAudioFormatFlagIsFloat
                             : (bits != 8 || aiff) ? kAudioFormatFlagIsSignedInteger
                                                   : 0) |
                            (aiff ? kAudioFormatFlagIsBigEndian : 0);
    return e;
}
Encoding Encoding::compressed(double rate, int ch, AudioFormatID codec) {
    Encoding e;
    e.container = codec == kAudioFormatMPEGLayer3 ? kAudioFileMP3Type
                  : codec == kAudioFormatFLAC     ? kAudioFileFLACType
                                                  : kAudioFileM4AType;
    e.format.mSampleRate = rate;
    e.format.mFormatID = codec;
    e.format.mChannelsPerFrame = ch;
    e.bits = codec == kAudioFormatAppleLossless || codec == kAudioFormatFLAC ? 24 : 0;
    e.bitRate = codec == kAudioFormatMPEGLayer3 ? (rate >= 32000   ? 192000
                                                   : rate >= 16000 ? 96000
                                                                   : 48000)
                                                : (rate < 44100 ? 96000 : 128000) * ch;
    if (codec == kAudioFormatAppleLossless)
        e.format.mFormatFlags = kAppleLosslessFormatFlag_24BitSourceData;
    if (codec == kAudioFormatFLAC)
        e.format.mBitsPerChannel = 24;
    if (codec != kAudioFormatMPEGLayer3) {
        UInt32 size = sizeof(e.format);
        check(AudioFormatGetProperty(kAudioFormatProperty_FormatInfo, 0, nullptr, &size, &e.format),
              "无法配置音频编码");
    }
    return e;
}
Encoding Encoding::inspect(const std::filesystem::path &p) {
    if (isOggFile(p))
        return inspectVorbis(p);
    URL url(p);
    AudioHandle f;
    check(AudioFileOpenURL(url.value, kAudioFileReadPermission, 0, &f.value), "无法读取音频格式");
    Encoding e;
    UInt32 size = sizeof(e.format);
    check(AudioFileGetProperty(f.value, kAudioFilePropertyDataFormat, &size, &e.format),
          "无法读取编码参数");
    auto integer = [&](AudioFilePropertyID id) {
        UInt32 v = 0, n = sizeof(v);
        AudioFileGetProperty(f.value, id, &n, &v);
        return v;
    };
    e.container = integer(kAudioFilePropertyFileFormat);
    e.bitRate = integer(kAudioFilePropertyBitRate);
    e.bits = e.format.mBitsPerChannel ? e.format.mBitsPerChannel
                                      : integer(kAudioFilePropertySourceBitDepth);
    if (e.format.mFormatID == kAudioFormatMPEGLayer3) {
        std::ifstream file(p, std::ios::binary);
        char header[10]{};
        file.read(header, 10);
        size_t at = 0;
        if (std::memcmp(header, "ID3", 3) == 0)
            at = 10 + ((header[6] & 127) << 21) + ((header[7] & 127) << 14) +
                 ((header[8] & 127) << 7) + (header[9] & 127);
        file.seekg(at);
        std::string data(1024, '\0');
        file.read(data.data(), 1024);
        e.variableMP3 = data.find("Xing") != std::string::npos;
    }
    return e;
}
Source::Source(std::filesystem::path p) : path(std::filesystem::canonical(p)) {
    if (stat(path.c_str(), &snapshot) || !S_ISREG(snapshot.st_mode))
        throw std::runtime_error("源文件不可读。");
    encoding = Encoding::inspect(path);
    assertUnchanged();
}
Source::Source(std::filesystem::path p, Encoding e, std::string wrapper,
               std::shared_ptr<ImportFiles> files)
    : path(std::filesystem::canonical(p)), encoding(e), encryptedFormat(std::move(wrapper)),
      importFiles(std::move(files)) {
    if (stat(path.c_str(), &snapshot) || !S_ISREG(snapshot.st_mode))
        throw std::runtime_error("源文件不可读。");
}
bool writableEncoding(const Encoding &e) {
    return e.container != oggContainer;
}
bool Source::canOverwrite() const {
    return encryptedFormat.empty() && writableEncoding(encoding) && !encryptedExtension(path);
}
std::string Source::label() const {
    return encryptedFormat.empty() ? encoding.label() : encryptedFormat + " → " + encoding.label();
}
void Source::assertUnchanged() const {
    struct stat now{};
    if (stat(path.c_str(), &now) || now.st_ino != snapshot.st_ino ||
        now.st_dev != snapshot.st_dev || now.st_size != snapshot.st_size ||
        now.st_mtimespec.tv_sec != snapshot.st_mtimespec.tv_sec ||
        now.st_mtimespec.tv_nsec != snapshot.st_mtimespec.tv_nsec)
        throw std::runtime_error("源文件在外部已修改，未覆盖也未删除。请保存为副本。");
}
Document readAudio(const std::filesystem::path &p, const std::function<void(double)> &progress,
                   uint64_t maxPCMBytes) {
    if (isOggFile(p))
        return readVorbis(p, progress, maxPCMBytes);
    URL url(p);
    ExtHandle file;
    check(ExtAudioFileOpenURL(url.value, &file.value), "无法打开音频");
    AudioStreamBasicDescription format{};
    UInt32 n = sizeof(format);
    check(ExtAudioFileGetProperty(file.value, kExtAudioFileProperty_FileDataFormat, &n, &format),
          "无法读取音频格式");
    if (format.mChannelsPerFrame < 1 || format.mChannelsPerFrame > 2)
        throw std::runtime_error("当前支持单声道和立体声。");
    auto client = floatFormat(format.mSampleRate, format.mChannelsPerFrame);
    check(ExtAudioFileSetProperty(file.value, kExtAudioFileProperty_ClientDataFormat,
                                  sizeof(client), &client),
          "无法配置音频解码");
    SInt64 length = 0;
    n = sizeof(length);
    check(ExtAudioFileGetProperty(file.value, kExtAudioFileProperty_FileLengthFrames, &n, &length),
          "无法读取音频长度");
    if (length <= 0 || length > INT64_MAX / 16)
        throw std::runtime_error("音频为空或过长。");
    if (uint64_t(length) > maxPCMBytes / (format.mChannelsPerFrame * sizeof(float)))
        throw std::runtime_error("导入音频过长：解码后的音频超过当前 2 GB 内存上限。");
    std::vector<float> samples;
    samples.reserve(size_t(length) * format.mChannelsPerFrame);
    std::vector<float> block(16384 * format.mChannelsPerFrame);
    while (Frame(samples.size() / format.mChannelsPerFrame) < length) {
        UInt32 count =
            UInt32(std::min<Frame>(16384, length - samples.size() / format.mChannelsPerFrame));
        AudioBufferList list{1,
                             {{format.mChannelsPerFrame, UInt32(block.size() * 4), block.data()}}};
        check(ExtAudioFileRead(file.value, &count, &list), "音频解码失败");
        if (!count)
            throw std::runtime_error("音频数据不完整。");
        samples.insert(samples.end(), block.begin(),
                       block.begin() + count * format.mChannelsPerFrame);
        if (progress)
            progress(double(samples.size() / format.mChannelsPerFrame) / length);
    }
    return Document::from(format.mSampleRate, format.mChannelsPerFrame, std::move(samples));
}
static void nativeWrite(const Document &d, const std::filesystem::path &p, const Encoding &e) {
    URL url(p);
    ExtHandle file;
    auto format = e.format;
    check(ExtAudioFileCreateWithURL(url.value, e.container, &format, nullptr,
                                    kAudioFileFlags_EraseFile, &file.value),
          "无法创建音频文件");
    auto client = floatFormat(d.rate, d.channels);
    check(ExtAudioFileSetProperty(file.value, kExtAudioFileProperty_ClientDataFormat,
                                  sizeof(client), &client),
          "无法配置音频编码输入");
    if (e.bitRate > 0 && format.mFormatID != kAudioFormatLinearPCM &&
        format.mFormatID != kAudioFormatAppleLossless && format.mFormatID != kAudioFormatFLAC) {
        AudioConverterRef conv = nullptr;
        UInt32 size = sizeof(conv);
        check(
            ExtAudioFileGetProperty(file.value, kExtAudioFileProperty_AudioConverter, &size, &conv),
            "无法配置编码码率");
        UInt32 rate = e.bitRate, rangeBytes = 0;
        if (AudioConverterGetPropertyInfo(conv, kAudioConverterApplicableEncodeBitRates,
                                          &rangeBytes, nullptr) == noErr &&
            rangeBytes) {
            std::vector<AudioValueRange> ranges(rangeBytes / sizeof(AudioValueRange));
            if (AudioConverterGetProperty(conv, kAudioConverterApplicableEncodeBitRates,
                                          &rangeBytes, ranges.data()) == noErr) {
                double best = rate, distance = 1e30;
                for (auto r : ranges) {
                    double candidate = std::clamp(double(rate), r.mMinimum, r.mMaximum);
                    if (abs(candidate - rate) < distance) {
                        distance = abs(candidate - rate);
                        best = candidate;
                    }
                }
                rate = UInt32(best);
            }
        }
        check(AudioConverterSetProperty(conv, kAudioConverterEncodeBitRate, sizeof(rate), &rate),
              "此采样率不支持所选码率");
        CFArrayRef config = nullptr;
        check(ExtAudioFileSetProperty(file.value, kExtAudioFileProperty_ConverterConfig,
                                      sizeof(config), &config),
              "编码配置失败");
    }
    for (Frame at = 0; at < d.frames(); at += 16384) {
        auto v = d.samples({at, std::min(d.frames(), at + 16384)});
        AudioBufferList list{1, {{UInt32(d.channels), UInt32(v.size() * 4), v.data()}}};
        check(ExtAudioFileWrite(file.value, UInt32(v.size() / d.channels), &list), "音频写入失败");
    }
    file.close();
}
static void mp3Write(const Document &d, const std::filesystem::path &p, const Encoding &e) {
    auto deleter = [](lame_global_flags *v) { lame_close(v); };
    std::unique_ptr<lame_global_flags, decltype(deleter)> lame(lame_init(), deleter);
    if (!lame)
        throw std::runtime_error("无法启动 MP3 编码器。");
    lame_set_in_samplerate(lame.get(), int(d.rate));
    lame_set_out_samplerate(lame.get(), int(d.rate));
    lame_set_num_channels(lame.get(), d.channels);
    lame_set_num_samples(lame.get(), d.frames());
    lame_set_quality(lame.get(), 2);
    lame_set_write_id3tag_automatic(lame.get(), 0);
    int rates[] = {8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 192, 224, 256, 320};
    int kbps = *std::min_element(std::begin(rates), std::end(rates), [&](int a, int b) {
        return abs(a - e.bitRate / 1000) < abs(b - e.bitRate / 1000);
    });
    if (e.variableMP3) {
        lame_set_VBR(lame.get(), vbr_abr);
        lame_set_VBR_mean_bitrate_kbps(lame.get(), kbps);
    } else
        lame_set_brate(lame.get(), kbps);
    if (lame_init_params(lame.get()) < 0)
        throw std::runtime_error("MP3 参数无效。");
    std::ofstream file(p, std::ios::binary);
    std::vector<unsigned char> bytes(32768);
    auto append = [&](int n) {
        if (n < 0)
            throw std::runtime_error("MP3 编码失败。");
        file.write((char *)bytes.data(), n);
        if (!file)
            throw std::runtime_error("MP3 文件写入失败。");
    };
    for (Frame at = 0; at < d.frames(); at += 16384) {
        auto v = d.samples({at, std::min(d.frames(), at + 16384)});
        size_t n = v.size() / d.channels;
        std::vector<float> left(n), right(n);
        for (size_t i = 0; i < n; ++i) {
            left[i] = v[i * d.channels];
            right[i] = v[i * d.channels + d.channels - 1];
        }
        append(lame_encode_buffer_ieee_float(lame.get(), left.data(), right.data(), int(n),
                                             bytes.data(), int(bytes.size())));
    }
    append(lame_encode_flush(lame.get(), bytes.data(), int(bytes.size())));
    size_t tag = lame_get_lametag_frame(lame.get(), bytes.data(), bytes.size());
    if (tag > bytes.size())
        throw std::runtime_error("MP3 时长标记过长。");
    if (tag) {
        file.seekp(0);
        file.write((char *)bytes.data(), tag);
    }
    file.close();
    if (!file)
        throw std::runtime_error("MP3 保存失败。");
}
void writeAudio(const Document &d, const std::filesystem::path &destination, const Encoding &e,
                const Source *source, bool exclusive) {
    if (encryptedExtension(destination))
        throw std::runtime_error("请使用普通音频扩展名；不能把音频写入 NCM/QMC 等加密格式文件。");
    if (!writableEncoding(e))
        throw std::runtime_error("该内部音频格式仅支持读取，请选择 WAV、FLAC 或其他可写格式。");
    if (source && !source->canOverwrite())
        throw std::runtime_error("加密或只读来源不能覆盖，请保存为副本。");
    if (d.frames() <= 0 || d.rate != e.format.mSampleRate ||
        d.channels != int(e.format.mChannelsPerFrame))
        throw std::runtime_error("音频为空，或采样率/声道不匹配。");
    if (e.format.mFormatID == kAudioFormatFLAC && d.frames() < 4608)
        throw std::runtime_error("极短音频请保存为 WAV、AIFF 或 ALAC。");
    if (source) {
        if (std::filesystem::weakly_canonical(destination) != source->path)
            throw std::runtime_error("覆盖目标不一致。");
        source->assertUnchanged();
    }
    if (std::filesystem::exists(destination) && !std::filesystem::is_regular_file(destination))
        throw std::runtime_error("目标不是普通文件。");
    auto temp =
        destination.parent_path() / (".shengke-" + std::to_string(getpid()) + "-" +
                                     std::to_string(d.revision) + "-XXXXXX." + e.extension());
    std::string name = temp.string();
    std::vector<char> pattern(name.begin(), name.end());
    pattern.push_back(0);
    int fd = mkstemps(pattern.data(), int(e.extension().size() + 1));
    if (fd < 0)
        throw std::runtime_error("无法创建临时保存文件。");
    close(fd);
    temp = pattern.data();
    try {
        if (e.format.mFormatID == kAudioFormatMPEGLayer3)
            mp3Write(d, temp, e);
        else
            nativeWrite(d, temp, e);
        auto actual = Encoding::inspect(temp);
        auto back = readAudio(temp);
        bool pcm = e.format.mFormatID == kAudioFormatLinearPCM,
             lossless = pcm || e.format.mFormatID == kAudioFormatAppleLossless ||
                        e.format.mFormatID == kAudioFormatFLAC;
        Frame tolerance = lossless ? 0 : std::max<Frame>(2304, llround(d.rate * .075));
        if (actual.container != e.container || actual.format.mFormatID != e.format.mFormatID ||
            actual.format.mSampleRate != d.rate || actual.format.mChannelsPerFrame != d.channels ||
            std::abs(back.frames() - d.frames()) > tolerance ||
            (pcm &&
             (actual.bits != e.bits || bool(actual.format.mFormatFlags & kAudioFormatFlagIsFloat) !=
                                           bool(e.format.mFormatFlags & kAudioFormatFlagIsFloat))))
            throw std::runtime_error("保存回读校验失败，原文件保持不变。");
        if (source)
            source->assertUnchanged();
        struct stat old{};
        if (stat(destination.c_str(), &old) == 0)
            chmod(temp.c_str(), old.st_mode & 0777);
        int result = exclusive ? renamex_np(temp.c_str(), destination.c_str(), RENAME_EXCL)
                               : rename(temp.c_str(), destination.c_str());
        if (result)
            throw std::runtime_error("无法替换目标文件：" + std::string(strerror(errno)));
    } catch (...) {
        std::filesystem::remove(temp);
        throw;
    }
}
std::vector<Encoding> copyFormats(const Document &d, double outputRate) {
    const double rate = outputRate ? outputRate : d.rate;
    std::vector<Encoding> out = {
        Encoding::pcm(rate, d.channels, 16), Encoding::pcm(rate, d.channels),
        Encoding::pcm(rate, d.channels, 32, true),
        Encoding::pcm(rate, d.channels, 24, false, true),
        Encoding::compressed(rate, d.channels, kAudioFormatAppleLossless)};
    if (std::llround(d.frames() * rate / d.rate) >= 4608)
        out.push_back(Encoding::compressed(rate, d.channels, kAudioFormatFLAC));
    if (rate == 32000 || rate == 44100 || rate == 48000)
        out.push_back(Encoding::compressed(rate, d.channels, kAudioFormatMPEG4AAC));
    for (double supported : {8000., 11025., 12000., 16000., 22050., 24000., 44100., 48000.})
        if (rate == supported)
            out.push_back(Encoding::compressed(rate, d.channels, kAudioFormatMPEGLayer3));
    return out;
}
struct ResampleInput {
    const Document &audio;
    Range range;
    UInt32 channels;
    double gainDB, fadeMS;
    Frame position;
    std::vector<float> block;
};
static OSStatus supply(AudioConverterRef, UInt32 *count, AudioBufferList *data,
                       AudioStreamPacketDescription **, void *opaque) {
    auto &in = *static_cast<ResampleInput *>(opaque);
    *count = std::min<UInt32>(*count, 16384);
    // The converter may request look-ahead beyond the last frame. Emit silence there
    // and let the output frame budget determine the exact duration.
    in.block.assign(size_t(*count) * in.channels, 0.f);
    const Frame frames = std::min<Frame>(*count, in.range.end - in.position);
    if (frames > 0) {
        auto samples = in.audio.samples({in.position, in.position + frames});
        if (!in.gainDB && in.channels == in.audio.channels)
            std::copy(samples.begin(), samples.end(), in.block.begin());
        else for (Frame i = 0; i < frames; ++i) {
            const float gain = gainMultiplier(in.position+i, in.range, in.gainDB, in.audio.rate, in.fadeMS);
            for (UInt32 ch = 0; ch < in.channels; ++ch)
                in.block[size_t(i)*in.channels+ch] =
                    samples[size_t(i)*in.audio.channels+std::min<int>(ch, in.audio.channels-1)] * gain;
        }
        in.position += frames;
    }
    data->mNumberBuffers = 1;
    data->mBuffers[0] = {in.channels, *count * in.channels * UInt32(sizeof(float)), in.block.data()};
    return noErr;
}
static std::vector<float> resample(const Document &d, Range range, double rate, UInt32 channels,
                                   double gainDB = 0, double fadeMS = 15) {
    ResampleInput input{d, range, channels, gainDB, fadeMS, range.begin, {}};
    auto a = floatFormat(d.rate, channels), b = floatFormat(rate, channels);
    Converter converter;
    check(AudioConverterNew(&a, &b, &converter.value), "无法创建重采样器");
    UInt32 quality = kAudioConverterQuality_Max;
    AudioConverterSetProperty(converter.value, kAudioConverterSampleRateConverterQuality,
                              sizeof(quality), &quality);
    const Frame frames = std::max<Frame>(1, llround(range.size() * rate / d.rate));
    std::vector<float> output(size_t(frames) * channels);
    for (Frame at = 0; at < frames;) {
        UInt32 count = UInt32(std::min<Frame>(16384, frames - at));
        AudioBufferList list{1, {{channels, count * channels * UInt32(sizeof(float)),
                                  output.data() + size_t(at) * channels}}};
        check(AudioConverterFillComplexBuffer(converter.value, supply, &input, &count, &list,
                                              nullptr), "音频重采样失败");
        if (!count) throw std::runtime_error("音频转换未完整输出。");
        at += count;
    }
    return output;
}
void writeCopy(const Document &d, const std::filesystem::path &path, const Encoding &encoding) {
    const double rate = encoding.format.mSampleRate;
    if (rate == d.rate) {
        writeAudio(d, path, encoding);
        return;
    }
    auto output = resample(d, {0, d.frames()}, rate, d.channels);
    writeAudio(Document::from(rate, d.channels, std::move(output)), path, encoding);
}
Document exportClip(const Document &d, Range r, double db, double gainFadeMS) {
    d.check(r);
    if (r.empty()) throw std::runtime_error("请先选择片段。");
    auto output = resample(d, r, 48000, 2, db, gainFadeMS);
    const Frame frames = output.size() / 2;
    Frame edge = std::min<Frame>(720, std::max<Frame>(1, (frames - 1) / 2));
    for (Frame i = 0; i < frames; ++i) {
        double t = std::min(1., double(std::min(i, frames - 1 - i)) / edge);
        float g = frames > 1 ? float(.5 - .5 * cos(3.141592653589793 * t)) : 0;
        for (int c = 0; c < 2; ++c)
            output[size_t(i) * 2 + c] *= g;
    }
    return Document::from(48000, 2, std::move(output));
}
} // namespace sk
