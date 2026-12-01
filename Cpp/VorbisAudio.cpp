#ifdef _WIN32
#include "../Windows/Decode.hpp"
#else
#include "AudioFile.hpp"
#endif
#include <array>
#include <cstring>
#include <fstream>
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_INTEGER_CONVERSION
#define STB_VORBIS_NO_COMMENTS
#include "../ThirdParty/stb/stb_vorbis.c"

namespace sk {
bool isOggFile(const std::filesystem::path &p) {
    std::ifstream f(p, std::ios::binary);
    char head[4]{};
    return bool(f.read(head, 4)) && std::memcmp(head, "OggS", 4) == 0;
}
struct VorbisHandle {
    stb_vorbis *value;
    explicit VorbisHandle(const std::filesystem::path &p) {
        int error = 0;
        #ifdef _WIN32
        FILE *input=_wfopen(p.c_str(),L"rb");
        value=input ? stb_vorbis_open_file(input,1,&error,nullptr) : nullptr;
#else
        value = stb_vorbis_open_filename(p.c_str(), &error, nullptr);
#endif
        if (!value)
            throw std::runtime_error("文件损坏或内部 Ogg 编码暂不支持（当前支持单流 Vorbis）。");
    }
    ~VorbisHandle() {
        stb_vorbis_close(value);
    }
};
static uint64_t validateOgg(const std::filesystem::path &p) {
    std::ifstream f(p, std::ios::binary);
    const uint64_t size = std::filesystem::file_size(p);
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t v = i << 24;
        for (int b = 0; b < 8; ++b)
            v = (v << 1) ^ ((v & 0x80000000) ? 0x04c11db7 : 0);
        table[i] = v;
    }
    uint64_t offset = 0, granule = 0;
    uint32_t serial = 0, nextPage = 0;
    bool ended = false;
    auto le = [](const uint8_t *p) {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
               (uint32_t(p[3]) << 24);
    };
    while (offset < size) {
        std::vector<uint8_t> page(27);
        if (!f.read(reinterpret_cast<char *>(page.data()), 27) ||
            std::memcmp(page.data(), "OggS", 4) || page[4] != 0)
            throw std::runtime_error("文件损坏：Ogg 页面不完整。");
        if (ended)
            throw std::runtime_error("暂不支持此版本：串接或多流 Ogg。");
        size_t segments = page[26];
        page.resize(27 + segments);
        if (!f.read(reinterpret_cast<char *>(page.data() + 27), segments))
            throw std::runtime_error("文件损坏：Ogg 分段表不完整。");
        size_t body = 0;
        for (size_t i = 27; i < page.size(); ++i)
            body += page[i];
        size_t header = page.size();
        page.resize(header + body);
        if (!f.read(reinterpret_cast<char *>(page.data() + header), body))
            throw std::runtime_error("文件损坏：Ogg 音频包不完整。");
        if (!offset) {
            if (!(page[5] & 2) || body < 7)
                throw std::runtime_error("文件损坏：Ogg 起始页无效。");
            if (body >= 8 && !std::memcmp(page.data() + header, "OpusHead", 8))
                throw std::runtime_error(
                    "暂不支持此版本：内部是 Ogg Opus，当前导入器只支持 Ogg Vorbis。");
            if (page[header] != 1 || std::memcmp(page.data() + header + 1, "vorbis", 6))
                throw std::runtime_error("暂不支持此版本：未知 Ogg 音频编码。");
            serial = le(page.data() + 14);
        } else if ((page[5] & 2) || le(page.data() + 14) != serial)
            throw std::runtime_error("暂不支持此版本：串接或多流 Ogg。");
        if (le(page.data() + 18) != nextPage++)
            throw std::runtime_error("文件损坏：Ogg 页面序号不连续。");
        uint32_t expected = le(page.data() + 22);
        std::fill_n(page.begin() + 22, 4, 0);
        uint32_t crc = 0;
        for (auto b : page)
            crc = (crc << 8) ^ table[((crc >> 24) ^ b) & 255];
        if (crc != expected)
            throw std::runtime_error("文件损坏：Ogg 校验失败。");
        granule = uint64_t(le(page.data() + 6)) | (uint64_t(le(page.data() + 10)) << 32);
        ended = page[5] & 4;
        offset += page.size();
    }
    if (!ended || !granule || granule > INT64_MAX)
        throw std::runtime_error("文件损坏：Ogg 结束页缺失或时长无效。");
    return granule;
}
#ifndef _WIN32
Encoding inspectVorbis(const std::filesystem::path &p) {
    VorbisHandle decoder(p);
    auto info = stb_vorbis_get_info(decoder.value);
    Encoding e;
    e.container = oggContainer;
    e.bits = 0;
    e.format.mFormatID = vorbisCodec;
    e.format.mSampleRate = info.sample_rate;
    e.format.mChannelsPerFrame = info.channels;
    return e;
}
#endif
Document readVorbis(const std::filesystem::path &p, const std::function<void(double)> &progress,
                    uint64_t maxBytes) {
    uint64_t length = validateOgg(p);
    VorbisHandle decoder(p);
    auto info = stb_vorbis_get_info(decoder.value);
    if (info.channels < 1 || info.channels > 2 || !info.sample_rate)
        throw std::runtime_error("当前支持单声道和立体声。");
    if (length > maxBytes / (info.channels * sizeof(float)))
        throw std::runtime_error("导入音频过长：解码后的音频超过当前内存上限。");
    std::vector<float> samples, block(size_t(16384) * info.channels);
    samples.reserve(size_t(length) * info.channels);
    while (true) {
        int n = stb_vorbis_get_samples_float_interleaved(decoder.value, info.channels, block.data(),
                                                         int(block.size()));
        if (stb_vorbis_get_error(decoder.value))
            throw std::runtime_error("文件损坏：Vorbis 音频包解码失败。");
        if (!n)
            break;
        if (samples.size() + size_t(n) * info.channels > length * info.channels)
            throw std::runtime_error("文件损坏：Vorbis 时长与音频数据不符。");
        samples.insert(samples.end(), block.begin(), block.begin() + size_t(n) * info.channels);
        if (progress)
            progress(double(samples.size() / info.channels) / length);
    }
    if (samples.size() / info.channels != length)
        throw std::runtime_error("文件损坏：Vorbis 音频数据不完整。");
    return Document::from(info.sample_rate, info.channels, std::move(samples));
}
} // namespace sk
