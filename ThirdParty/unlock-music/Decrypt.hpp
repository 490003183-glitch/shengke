// C++ adaptation of the pinned Unlock Music QMC algorithms. MIT.
// Copyright (c) 2019-2023 MengYX; C++ integration changes (c) 2026 Shengke contributors.
// TEA block routine also derives from Copyright 2015 The Go Authors (BSD-3-Clause).
// See LICENSE, LICENSE-Go and UPSTREAM.json. Decryption only; bounds checked by callers.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace sk::unlock {
using Bytes = std::vector<uint8_t>;
inline uint32_t be32(const uint8_t *p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
inline void put32(uint8_t *p, uint32_t v) {
    for (int i = 3; i >= 0; --i) { p[i] = uint8_t(v); v >>= 8; }
}
inline Bytes base64(const Bytes &raw) {
    static const std::string alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (raw.empty() || raw.size() > 65536 || raw.size() % 4)
        throw std::runtime_error("文件损坏：内置密钥编码无效。");
    Bytes out;
    for (size_t i = 0; i < raw.size(); i += 4) {
        uint32_t bits = 0; int padding = 0;
        for (int j = 0; j < 4; ++j) {
            if (raw[i+j] == '=') {
                if (j < 2 || i + 4 != raw.size()) throw std::runtime_error("文件损坏：密钥填充无效。");
                ++padding; bits <<= 6;
            } else {
                auto at = alphabet.find(char(raw[i+j]));
                if (at == std::string::npos || padding) throw std::runtime_error("文件损坏：密钥编码无效。");
                bits = (bits << 6) | uint32_t(at);
            }
        }
        out.push_back(uint8_t(bits >> 16));
        if (padding < 2) out.push_back(uint8_t(bits >> 8));
        if (!padding) out.push_back(uint8_t(bits));
    }
    return out;
}
inline void teaBlock(std::array<uint8_t,8> &block, const std::array<uint8_t,16> &key) {
    uint32_t y = be32(block.data()), z = be32(block.data()+4), sum = 0xe3779b90;
    uint32_t a = be32(key.data()), b = be32(key.data()+4), c = be32(key.data()+8), d = be32(key.data()+12);
    for (int i = 0; i < 16; ++i) {
        z -= ((y << 4) + c) ^ (y + sum) ^ ((y >> 5) + d);
        y -= ((z << 4) + a) ^ (z + sum) ^ ((z >> 5) + b);
        sum -= 0x9e3779b9;
    }
    put32(block.data(), y); put32(block.data()+4, z);
}
inline Bytes tencentTea(const Bytes &input, const std::array<uint8_t,16> &key) {
    if (input.size() < 16 || input.size() % 8 || input.size() > 65536)
        throw std::runtime_error("文件损坏：密钥长度无效。");
    std::array<uint8_t,8> previousCipher{}, previousX{};
    Bytes plain; plain.reserve(input.size());
    for (size_t at = 0; at < input.size(); at += 8) {
        std::array<uint8_t,8> x{};
        for (int j=0;j<8;++j) x[j] = input[at+j] ^ previousX[j];
        teaBlock(x,key);
        for (int j=0;j<8;++j) plain.push_back(x[j] ^ previousCipher[j]);
        previousX = x;
        std::copy_n(input.begin()+at, 8, previousCipher.begin());
    }
    size_t start = 1 + (plain[0] & 7) + 2;
    if (start + 7 > plain.size() || !std::all_of(plain.end()-7, plain.end(), [](uint8_t b){return b==0;}))
        throw std::runtime_error("文件损坏：内置密钥校验失败。");
    return Bytes(plain.begin()+start, plain.end()-7);
}
inline Bytes deriveKey(const Bytes &encoded) {
    auto key = base64(encoded);
    const std::string prefix = "QQMusic EncV2,Key:";
    if (key.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), key.begin())) {
        const std::array<uint8_t,16> a{0x33,0x38,0x36,0x5a,0x4a,0x59,0x21,0x40,0x23,0x2a,0x24,0x25,0x5e,0x26,0x29,0x28};
        const std::array<uint8_t,16> b{0x2a,0x2a,0x23,0x21,0x28,0x23,0x24,0x25,0x26,0x5e,0x61,0x31,0x63,0x5a,0x2c,0x54};
        key = base64(tencentTea(tencentTea(Bytes(key.begin()+18,key.end()),a),b));
    }
    if (key.size() < 24) throw std::runtime_error("文件损坏：内置密钥过短。");
    const uint8_t simple[]{0x69,0x56,0x46,0x38,0x2b,0x20,0x15,0x0b};
    std::array<uint8_t,16> tea{};
    for (int i=0;i<8;++i) { tea[i*2] = simple[i]; tea[i*2+1] = key[i]; }
    auto tail = tencentTea(Bytes(key.begin()+8,key.end()),tea);
    key.resize(8); key.insert(key.end(),tail.begin(),tail.end());
    if (key.size() > 4096) throw std::runtime_error("暂不支持此版本：QMC 密钥过长。");
    return key;
}
inline const std::array<uint8_t,256> staticBox = {
    0x77,0x48,0x32,0x73,0xde,0xf2,0xc0,0xc8,0x95,0xec,0x30,0xb2,0x51,0xc3,0xe1,0xa0,
    0x9e,0xe6,0x9d,0xcf,0xfa,0x7f,0x14,0xd1,0xce,0xb8,0xdc,0xc3,0x4a,0x67,0x93,0xd6,
    0x28,0xc2,0x91,0x70,0xca,0x8d,0xa2,0xa4,0xf0,0x08,0x61,0x90,0x7e,0x6f,0xa2,0xe0,
    0xeb,0xae,0x3e,0xb6,0x67,0xc7,0x92,0xf4,0x91,0xb5,0xf6,0x6c,0x5e,0x84,0x40,0xf7,
    0xf3,0x1b,0x02,0x7f,0xd5,0xab,0x41,0x89,0x28,0xf4,0x25,0xcc,0x52,0x11,0xad,0x43,
    0x68,0xa6,0x41,0x8b,0x84,0xb5,0xff,0x2c,0x92,0x4a,0x26,0xd8,0x47,0x6a,0x7c,0x95,
    0x61,0xcc,0xe6,0xcb,0xbb,0x3f,0x47,0x58,0x89,0x75,0xc3,0x75,0xa1,0xd9,0xaf,0xcc,
    0x08,0x73,0x17,0xdc,0xaa,0x9a,0xa2,0x16,0x41,0xd8,0xa2,0x06,0xc6,0x8b,0xfc,0x66,
    0x34,0x9f,0xcf,0x18,0x23,0xa0,0x0a,0x74,0xe7,0x2b,0x27,0x70,0x92,0xe9,0xaf,0x37,
    0xe6,0x8c,0xa7,0xbc,0x62,0x65,0x9c,0xc2,0x08,0xc9,0x88,0xb3,0xf3,0x43,0xac,0x74,
    0x2c,0x0f,0xd4,0xaf,0xa1,0xc3,0x01,0x64,0x95,0x4e,0x48,0x9f,0xf4,0x35,0x78,0x95,
    0x7a,0x39,0xd6,0x6a,0xa0,0x6d,0x40,0xe8,0x4f,0xa8,0xef,0x11,0x1d,0xf3,0x1b,0x3f,
    0x3f,0x07,0xdd,0x6f,0x5b,0x19,0x30,0x19,0xfb,0xef,0x0e,0x37,0xf0,0x0e,0xcd,0x16,
    0x49,0xfe,0x53,0x47,0x13,0x1a,0xbd,0xa4,0xf1,0x40,0x19,0x60,0x0e,0xed,0x68,0x09,
    0x06,0x5f,0x4d,0xcf,0x3d,0x1a,0xfe,0x20,0x77,0xe4,0xd9,0xda,0xf9,0xa4,0x2b,0x76,
    0x1c,0x71,0xdb,0x00,0xbc,0xfd,0x0c,0x6c,0xa5,0x47,0xf7,0xf6,0x00,0x79,0x4a,0x11
};
inline void staticDecrypt(Bytes &bytes, uint64_t offset) {
    for (auto &b : bytes) {
        uint64_t p = offset++; if (p > 0x7fff) p %= 0x7fff;
        b ^= staticBox[(p*p+27)&255];
    }
}
class QmcCipher {
    Bytes key, seed;
    uint32_t hash = 1;
    size_t segmentKey(uint64_t id) const {
        auto value = key[id % key.size()];
        if (!value) throw std::runtime_error("暂不支持此版本：RC4 密钥包含无效分段种子。");
        return uint64_t(std::floor(double(hash) / (double(id + 1) * value) * 100.)) % key.size();
    }
  public:
    explicit QmcCipher(Bytes k) : key(std::move(k)), seed(key.size()) {
        if (key.empty() || key.size() > 4096) throw std::runtime_error("文件损坏：QMC 密钥无效。");
        if (key.size() <= 300) return;
        for (size_t i=0;i<seed.size();++i) seed[i] = uint8_t(i);
        for (size_t i=0,j=0;i<seed.size();++i) { j=(seed[i]+j+key[i])%seed.size(); std::swap(seed[i],seed[j]); }
        for (auto b : key) if (b) { uint32_t next=hash*b; if (!next || next<=hash) break; hash=next; }
    }
    void decrypt(Bytes &bytes, uint64_t offset) const {
        if (key.size() <= 300) {
            for (auto &b : bytes) {
                uint64_t p=offset++; if (p>0x7fff) p%=0x7fff;
                size_t i=(p*p+71214)%key.size(), r=((i&7)+4)%8;
                b ^= uint8_t((key[i]<<r)|(key[i]>>r));
            }
            return;
        }
        size_t pos=0;
        while (pos<bytes.size() && offset<128) bytes[pos++] ^= key[segmentKey(offset++)];
        while (pos<bytes.size()) {
            size_t n=std::min<size_t>(5120-offset%5120,bytes.size()-pos);
            auto s=seed; size_t skip=offset%5120+segmentKey(offset/5120), j=0,k=0;
            for (size_t i=0;i<skip+n;++i) {
                j=(j+1)%key.size(); k=(k+s[j])%key.size(); std::swap(s[j],s[k]);
                if (i>=skip) bytes[pos+i-skip] ^= s[(s[j]+s[k])%key.size()];
            }
            pos+=n; offset+=n;
        }
    }
};
} // namespace sk::unlock
