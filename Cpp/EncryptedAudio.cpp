#ifdef _WIN32
#include "../Windows/Decode.hpp"
#else
#include "EncryptedAudio.hpp"
#endif
#include "../ThirdParty/unlock-music/Decrypt.hpp"
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <CommonCrypto/CommonCryptor.h>
#endif
#include <cstring>
#include <fstream>

namespace sk {
using unlock::Bytes;
static uint32_t le32(const uint8_t *p) {
    return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0];
}
class Input {
    std::ifstream file;

  public:
    uint64_t size;
    explicit Input(const std::filesystem::path &path) : file(path, std::ios::binary), size(0) {
        if (!file || !std::filesystem::is_regular_file(path))
            throw std::runtime_error("源文件不可读。");
        size = std::filesystem::file_size(path);
    }
    Bytes read(uint64_t start, size_t count) {
        if (start > size || count > size - start)
            throw std::runtime_error("文件损坏：数据长度超出文件边界。");
        Bytes b(count);
        file.clear();
        file.seekg(start);
        file.read(reinterpret_cast<char *>(b.data()), count);
        if (!file)
            throw std::runtime_error("文件损坏：数据读取不完整。");
        return b;
    }
    uint32_t little(uint64_t at) {
        auto b = read(at, 4);
        return le32(b.data());
    }
};
static bool starts(const Bytes &b, const char *text, size_t n) {
    return b.size() >= n && std::memcmp(b.data(), text, n) == 0;
}
static std::string audioExtension(const Bytes &head) {
    if (starts(head, "fLaC", 4))
        return "flac";
    if (starts(head, "OggS", 4))
        return "ogg";
    if (starts(head, "ID3", 3) || (head.size() > 3 && head[0] == 0xff && (head[1] & 0xe0) == 0xe0 &&
                                   (head[1] & 6) && (head[2] & 0xf0) != 0xf0))
        return "mp3";
    if (head.size() >= 12 && starts(head, "RIFF", 4) &&
        std::memcmp(head.data() + 8, "WAVE", 4) == 0)
        return "wav";
    if (head.size() >= 12 && starts(head, "FORM", 4) &&
        (std::memcmp(head.data() + 8, "AIFF", 4) == 0 ||
         std::memcmp(head.data() + 8, "AIFC", 4) == 0))
        return "aiff";
    if (head.size() >= 12 && std::memcmp(head.data() + 4, "ftyp", 4) == 0)
        return "m4a";
    // ADTS: distinguish AAC's layer bits from MPEG audio above.
    if (head.size() > 3 && head[0] == 0xff && (head[1] & 0xf6) == 0xf0)
        return "aac";
    return "";
}
static std::string extension(const std::filesystem::path &p) {
    auto s = p.extension().string();
    for (char &c : s)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool encryptedExtension(const std::filesystem::path &p) {
    auto e = extension(p);
    if (e.rfind(".qmc", 0) == 0 || e.rfind(".mflac", 0) == 0 || e.rfind(".mgg", 0) == 0)
        return true;
    for (auto known :
         {".ncm", ".kwm", ".kgm",  ".kgma",   ".vpr", ".moo", ".mooflac", ".tm0",  ".tm2", ".tm3",
          ".tm6", ".tm8", ".joox", ".ofl_en", ".xm",  ".x2m", ".x3m",     ".mg3d", ".bkc", ".tkm"})
        if (e == known)
            return true;
    return false;
}
static constexpr char kgmMagic[] =
    "\x7c\xd5\x32\xeb\x86\x02\x7f\x4b\xa8\xaf\xa6\x8e\x0f\xff\x99\x14";
static constexpr char vprMagic[] =
    "\x05\x28\xbc\x96\xe9\xe4\x5a\x43\x91\xaa\xbd\xd0\x7a\xf5\x36\x31";
static bool kwmHeader(const Bytes &b) {
    return starts(b, "yeelion-kuwo-tme", 16) || starts(b, "yeelion-kuwo\0\0\0\0", 16);
}
static bool base64Text(const Bytes &b) {
    return !b.empty() && b.size() % 4 == 0 && std::all_of(b.begin(), b.end(), [](uint8_t c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
               c == '+' || c == '/' || c == '=';
    });
}
bool needsImportWorker(const std::filesystem::path &p) {
    if (encryptedExtension(p))
        return true;
    Input input(p);
    auto head = input.read(0, std::min<uint64_t>(64, input.size));
    if (starts(head, "CTENFDAM", 8) || kwmHeader(head) || starts(head, kgmMagic, 16) ||
        starts(head, vprMagic, 16) || starts(head, "OggS", 4))
        return true;
    if (!audioExtension(head).empty())
        return false;
    auto trial = head;
    unlock::staticDecrypt(trial, 0);
    if (!audioExtension(trial).empty())
        return true;
    if (input.size < 8)
        return false;
    auto tail = input.read(input.size - 8, 8);
    if (std::memcmp(tail.data() + 4, "QTag", 4) == 0 ||
        std::memcmp(tail.data() + 4, "STag", 4) == 0)
        return true;
    uint32_t n = le32(tail.data() + 4);
    return n >= 24 && n <= 4096 && n + 4 < input.size &&
           base64Text(input.read(input.size - 4 - n, n));
}
DecodedPayload decodeMusicFile(const std::filesystem::path &p,
                               const std::filesystem::path &directory,
                               const std::function<void(double)> &progress) {
    Input input(p);
    if (input.size < 16)
        throw std::runtime_error("文件损坏：文件过短。");
    auto head = input.read(0, std::min<uint64_t>(64, input.size));
    uint64_t start = 0, length = input.size;
    std::string wrapper;
    std::function<void(Bytes &, uint64_t)> decode = [](Bytes &, uint64_t) {};
    if (starts(head, "CTENFDAM", 8)) {
        wrapper = "NCM";
        uint32_t n = input.little(10);
        if (!n || n > 65536 || n % 16)
            throw std::runtime_error("文件损坏：NCM 密钥块无效。");
        auto encrypted = input.read(14, n);
        for (auto &b : encrypted)
            b ^= 0x64;
        Bytes plain(n + 16);
        size_t actual = 0;
        constexpr char key[] = "hzHRAmso5kInbaxW";
#ifdef _WIN32
        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_KEY_HANDLE handle = nullptr;
        ULONG count = 0;
        NTSTATUS status = BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0);
        if (status >= 0) status = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_ECB, sizeof(BCRYPT_CHAIN_MODE_ECB), 0);
        if (status >= 0) status = BCryptGenerateSymmetricKey(alg, &handle, nullptr, 0, (PUCHAR)key, 16, 0);
        if (status >= 0) status = BCryptDecrypt(handle, encrypted.data(), (ULONG)encrypted.size(), nullptr, nullptr, 0, plain.data(), (ULONG)plain.size(), &count, BCRYPT_BLOCK_PADDING);
        if (handle) BCryptDestroyKey(handle);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        actual = count;
        constexpr int kCCSuccess = 0;
#else
        auto status = CCCrypt(kCCDecrypt, kCCAlgorithmAES, kCCOptionECBMode | kCCOptionPKCS7Padding,
                              key, 16, nullptr, encrypted.data(), encrypted.size(), plain.data(),
                              plain.size(), &actual);
#endif
        if (status != kCCSuccess || actual <= 17 ||
            std::memcmp(plain.data(), "neteasecloudmusic", 17) != 0)
            throw std::runtime_error("文件损坏：NCM 密钥校验失败。");
        plain.resize(actual);
        std::array<uint8_t, 256> box{}, mask{};
        for (int i = 0; i < 256; ++i)
            box[i] = uint8_t(i);
        for (int i = 0, j = 0; i < 256; ++i) {
            j = (j + box[i] + plain[17 + i % (actual - 17)]) & 255;
            std::swap(box[i], box[j]);
        }
        for (int i = 0; i < 256; ++i) {
            int j = (i + 1) & 255;
            mask[i] = box[(box[j] + box[(j + box[j]) & 255]) & 255];
        }
        uint64_t metaAt = 14 + n;
        uint64_t imageAt = metaAt + 4 + input.little(metaAt);
        auto cover = input.read(imageAt, 13);
        uint32_t allocation = le32(cover.data() + 5), used = le32(cover.data() + 9);
        if (used > allocation)
            throw std::runtime_error("文件损坏：NCM 封面长度无效。");
        start = imageAt + 13 + allocation;
        if (start >= input.size)
            throw std::runtime_error("文件损坏：NCM 没有完整音频数据。");
        length = input.size - start;
        decode = [mask](Bytes &b, uint64_t offset) {
            for (auto &v : b)
                v ^= mask[(offset++) & 255];
        };
    } else if (kwmHeader(head)) {
        wrapper = "KWM · 经典头";
        auto key = input.read(24, 8);
        uint64_t value = 0;
        for (int i = 7; i >= 0; --i)
            value = (value << 8) | key[i];
        auto number = std::to_string(value);
        constexpr char maskText[] = "MoOtOiTvINGwd2E6n0E1i7L5t2IoOoNk";
        std::array<uint8_t, 32> mask{};
        for (int i = 0; i < 32; ++i)
            mask[i] = uint8_t(maskText[i] ^ number[i % number.size()]);
        start = 1024;
        if (input.size <= start)
            throw std::runtime_error("文件损坏：KWM 音频数据缺失。");
        length = input.size - start;
        decode = [mask](Bytes &b, uint64_t offset) {
            for (auto &v : b)
                v ^= mask[(offset++) % 32];
        };
    } else if (starts(head, kgmMagic, 16) || starts(head, vprMagic, 16)) {
        auto version = input.little(20);
        throw std::runtime_error(std::string("暂不支持此版本：") +
                                 (starts(head, kgmMagic, 16) ? "KGM" : "VPR") + " 版本 " +
                                 std::to_string(version) + " 尚未接入。");
    } else if (!audioExtension(head).empty()) {
        if (encryptedExtension(p))
            wrapper = "普通音频（加密扩展名）";
    } else {
        auto trial = head;
        unlock::staticDecrypt(trial, 0);
        auto tail = input.read(input.size - 8, 8);
        if (!audioExtension(trial).empty()) {
            wrapper = "QMC · Static";
            decode = unlock::staticDecrypt;
        } else if (std::memcmp(tail.data() + 4, "STag", 4) == 0) {
            throw std::runtime_error(
                "缺少密钥：此 QMC 文件使用 STag，未内置可用 ekey；当前不能导入。");
        } else {
            Bytes encoded;
            bool tagged = std::memcmp(tail.data() + 4, "QTag", 4) == 0;
            uint32_t n = tagged ? unlock::be32(tail.data()) : le32(tail.data() + 4);
            uint64_t trailer = tagged ? 8 : 4;
            if (n >= 24 && n <= 65536 && uint64_t(n) + trailer < input.size) {
                encoded = input.read(input.size - trailer - n, n);
                if (tagged) {
                    auto comma = std::find(encoded.begin(), encoded.end(), ',');
                    if (comma == encoded.end())
                        throw std::runtime_error("文件损坏：QTag 密钥字段缺失。");
                    encoded.erase(comma, encoded.end());
                }
            }
            if (!base64Text(encoded)) {
                if (tagged)
                    throw std::runtime_error("文件损坏：QTag 尾部结构无效。");
                throw std::runtime_error("暂不支持此版本：未识别出音频结构或可用内置密钥；需要外部 "
                                         "ekey 的变种尚不能导入。");
            }
            auto key = unlock::deriveKey(encoded);
            auto cipher = std::make_shared<unlock::QmcCipher>(key);
            wrapper = key.size() > 300 ? "QMC · RC4" : "QMC · Map";
            if (tagged)
                wrapper += " · QTag";
            length = input.size - trailer - n;
            decode = [cipher](Bytes &b, uint64_t offset) { cipher->decrypt(b, offset); };
        }
    }
    auto first = input.read(start, std::min<uint64_t>(64, length));
    decode(first, 0);
    auto ext = audioExtension(first);
    if (ext.empty())
        throw std::runtime_error("文件损坏：解码结果没有有效音频头，或内部音频编码暂不支持。");
    auto output = directory / ("payload." + ext);
    std::ofstream file(output, std::ios::binary | std::ios::trunc);
    if (!file)
        throw std::runtime_error("无法创建导入临时文件。");
    for (uint64_t at = 0; at < length;) {
        auto b = input.read(start + at, std::min<uint64_t>(65536, length - at));
        decode(b, at);
        file.write(reinterpret_cast<const char *>(b.data()), b.size());
        if (!file)
            throw std::runtime_error("导入临时文件写入失败。");
        at += b.size();
        if (progress)
            progress(double(at) / length);
    }
    file.close();
    if (!file)
        throw std::runtime_error("导入临时文件写入失败。");
    return {output, wrapper};
}
} // namespace sk
