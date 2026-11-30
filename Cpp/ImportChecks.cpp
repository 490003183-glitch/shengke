#include "../ThirdParty/unlock-music/Decrypt.hpp"
#include "EncryptedAudio.hpp"
#include <fstream>
#include <iostream>
using namespace sk;
namespace fs = std::filesystem;
using unlock::Bytes;
static Bytes read(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in)
        throw std::runtime_error("fixture missing: " + p.string());
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
static void write(const fs::path &p, const Bytes &b) {
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char *>(b.data()), b.size());
    if (!out)
        throw std::runtime_error("fixture write failed");
}
int main(int argc, const char **argv) {
    if (argc < 3)
        return 2;
    int count = 0;
    auto check = [&](bool ok, const std::string &name) {
        if (!ok)
            throw std::runtime_error(name);
        std::cout << "PASS " << ++count << " " << name << std::endl;
    };
    try {
        fs::path root = argv[1], worker = argv[2];
        fs::create_directories(root);
        auto imports = root / "imports";
        auto load = [&](const fs::path &path) {
            return importInWorker(path, worker, imports, {}, {});
        };
        auto fails = [&](const fs::path &path, const std::string &message) {
            bool failed = false;
            try {
                load(path);
            } catch (const std::exception &e) {
                failed = std::string(e.what()).find(message) != std::string::npos;
                std::cout << "  " << e.what() << std::endl;
            }
            check(failed, "reject " + path.filename().string() + " with " + message);
            check(fs::is_empty(imports), "failed import clears its temporary files");
        };
        std::vector<float> samples(48000 * 2 * 3);
        for (size_t i = 0; i < samples.size() / 2; ++i) {
            samples[i * 2] = .25 * std::sin(i * 440. * 6.283185307 / 48000);
            samples[i * 2 + 1] = .2 * std::sin(i * 660. * 6.283185307 / 48000);
        }
        auto tone = Document::from(48000, 2, std::move(samples));
        writeAudio(tone, root / "tone.wav", Encoding::pcm(48000, 2));
        writeAudio(tone, root / "tone.mp3", Encoding::compressed(48000, 2, kAudioFormatMPEGLayer3));
        writeAudio(tone, root / "tone.flac", Encoding::compressed(48000, 2, kAudioFormatFLAC));
        auto mp3 = read(root / "tone.mp3");
        auto encrypted = mp3;
        unlock::staticDecrypt(encrypted, 0);
        write(root / "tone.qmc0", encrypted);
        fs::copy_file(root / "tone.qmc0", root / "renamed.data",
                      fs::copy_options::overwrite_existing);
        check(needsImportWorker(root / "renamed.data"),
              "content detects Static QMC with unrelated extension");
        fs::path decodedPath, cache;
        {
            auto imported = load(root / "renamed.data");
            check(imported.source.encryptedFormat == "QMC · Static" &&
                      !imported.source.canOverwrite(),
                  "original path and encryption format remain separate");
            decodedPath = imported.source.importFiles->decodedPath;
            cache = imported.source.importFiles->directory;
            check(read(decodedPath) == mp3, "decryption preserves exact original MP3 bytes");
            auto plain = readAudio(root / "tone.mp3");
            check(imported.audio.samples({0, imported.audio.frames()}) ==
                      plain.samples({0, plain.frames()}),
                  "worker PCM matches ordinary MP3 decoder");
            bool denied = false;
            try {
                writeAudio(imported.audio, imported.source.path, imported.source.encoding,
                           &imported.source);
            } catch (...) {
                denied = true;
            }
            check(denied && read(root / "renamed.data") == encrypted,
                  "encrypted source cannot be overwritten even with unrelated extension");
            writeAudio(imported.audio, root / "copy.wav",
                       Encoding::pcm(imported.audio.rate, imported.audio.channels));
            auto back = readAudio(root / "copy.wav");
            check(back.frames() == imported.audio.frames() && back.channels == 2 &&
                      back.rate == 48000,
                  "WAV save/readback retains duration, rate and channels");
            denied = false;
            try {
                writeAudio(imported.audio, root / "copy.ncm", Encoding::pcm(48000, 2));
            } catch (...) {
                denied = true;
            }
            check(denied && !fs::exists(root / "copy.ncm"),
                  "ordinary payload cannot be saved under encrypted extension");
            denied = false;
            try {
                writeAudio(imported.audio, root / "copy.wav", Encoding::pcm(48000, 2), nullptr,
                           true);
            } catch (...) {
                denied = true;
            }
            check(denied, "exclusive conversion protects a colliding filename");
        }
        check(!fs::exists(cache), "closing last source owner removes decoded payload and cache");
        write(root / "plain.ncm", read(root / "tone.flac"));
        {
            auto imported = load(root / "plain.ncm");
            check(!imported.source.canOverwrite() && imported.source.encoding.extension() == "flac",
                  "plain FLAC disguised as NCM stays import-only");
        }
        bool cancelled = false;
        try {
            importInWorker(
                root / "tone.qmc0", worker, imports,
                [&](double p) {
                    if (p > 0)
                        cancelled = true;
                },
                [&] { return cancelled; });
            check(false, "cancel throws");
        } catch (const ImportCancelled &) {
            check(cancelled && fs::is_empty(imports),
                  "cancel after child progress reaps child and removes cache");
        }
        Bytes broken(32);
        std::copy_n("CTENFDAM", 8, broken.begin());
        broken[10] = 255;
        write(root / "broken.ncm", broken);
        fails(root / "broken.ncm", "文件损坏");
        broken.assign(100, 0);
        std::copy_n("STag", 4, broken.end() - 4);
        write(root / "missing.mflac", broken);
        fails(root / "missing.mflac", "缺少密钥");
        std::copy_n("QTag", 4, broken.end() - 4);
        write(root / "bad-tag.mgg", broken);
        fails(root / "bad-tag.mgg", "文件损坏");
        broken.assign(100, 0);
        write(root / "unknown.kgm", broken);
        fails(root / "unknown.kgm", "暂不支持此版本");
        const unsigned char kgm[]{0x7c, 0xd5, 0x32, 0xeb, 0x86, 0x02, 0x7f, 0x4b,
                                  0xa8, 0xaf, 0xa6, 0x8e, 0x0f, 0xff, 0x99, 0x14};
        std::copy_n(kgm, 16, broken.begin());
        broken[20] = 4;
        write(root / "version.data", broken);
        check(needsImportWorker(root / "version.data"),
              "KGM header detected without matching extension");
        fails(root / "version.data", "KGM 版本 4");
        { // Classical KWM: header 1024 bytes, known decimal file seed 12345.
            Bytes b(1024);
            std::copy_n("yeelion-kuwo-tme", 16, b.begin());
            b[24] = 0x39;
            b[25] = 0x30;
            const std::string mask = "MoOtOiTvINGwd2E6n0E1i7L5t2IoOoNk", seed = "12345";
            for (size_t i = 0; i < mp3.size(); ++i)
                b.push_back(mp3[i] ^ mask[i % 32] ^ seed[(i % 32) % seed.size()]);
            write(root / "classic.kwm", b);
            auto imported = load(root / "classic.kwm");
            check(read(imported.source.importFiles->decodedPath) == mp3,
                  "classical KWM synthetic header restores MP3 bytes");
        }
        bool workerFailed = false;
        try {
            importInWorker(root / "tone.qmc0", "/usr/bin/false", imports, {}, {});
        } catch (...) {
            workerFailed = true;
        }
        check(workerFailed && fs::is_empty(imports),
              "unexpected child exit clears temporary files");
        {
            Source normal(root / "tone.wav");
            writeAudio(tone, normal.path, normal.encoding, &normal);
            check(readAudio(normal.path).frames() == tone.frames(),
                  "ordinary WAV overwrite remains usable");
        }
        // Real upstream vectors are optional inputs, never redistributed in the source archive.
        if (argc > 3) {
            fs::path data = argv[3];
            for (auto name : {"qmc0_static", "mflac_map", "mgg_map", "mflac_rc4", "mflac0_rc4"}) {
                auto raw = read(data / (std::string(name) + "_raw.bin"));
                auto expected = read(data / (std::string(name) + "_target.bin"));
                auto body = raw;
                if (std::string(name) == "qmc0_static")
                    unlock::staticDecrypt(body, 0);
                else {
                    auto key = unlock::deriveKey(read(data / (std::string(name) + "_key_raw.bin")));
                    check(key == read(data / (std::string(name) + "_key.bin")),
                          std::string(name) + " embedded-key reference vector");
                    unlock::QmcCipher(key).decrypt(body, 0);
                }
                check(body == expected,
                      std::string(name) + " 65536-byte independent plaintext reference");
                if (std::string(name) == "qmc0_static")
                    continue;
                auto key = unlock::deriveKey(read(data / (std::string(name) + "_key_raw.bin")));
                auto full = read(root / "tone.flac");
                unlock::QmcCipher(key).decrypt(full, 0);
                auto suffix = read(data / (std::string(name) + "_suffix.bin"));
                full.insert(full.end(), suffix.begin(), suffix.end());
                auto path = root / (std::string(name) + ".mflac");
                write(path, full);
                {
                    auto imported = load(path);
                    check(read(imported.source.importFiles->decodedPath) ==
                                  read(root / "tone.flac") &&
                              imported.audio.frames() == tone.frames(),
                          std::string(name) + " full synthetic FLAC process import");
                }
            }
            auto key = unlock::deriveKey(read(data / "mflac_map_key_raw.bin"));
            auto payload = read(root / "tone.flac");
            unlock::QmcCipher(key).decrypt(payload, 0);
            auto trailer = read(data / "mflac_map_key_raw.bin");
            std::string fields = ",12345,2";
            trailer.insert(trailer.end(), fields.begin(), fields.end());
            uint32_t n = uint32_t(trailer.size());
            payload.insert(payload.end(), trailer.begin(), trailer.end());
            for (int shift = 24; shift >= 0; shift -= 8)
                payload.push_back(uint8_t(n >> shift));
            payload.insert(payload.end(), {'Q', 'T', 'a', 'g'});
            write(root / "tagged.mflac", payload);
            {
                auto imported = load(root / "tagged.mflac");
                check(read(imported.source.importFiles->decodedPath) == read(root / "tone.flac"),
                      "QTag footer restores complete FLAC payload");
            }
        }
        if (argc > 4) {
            auto imported = load(argv[4]);
            auto &a = imported.audio;
            std::cout << "REAL NCM: " << a.seconds() << " s / " << a.rate << " Hz / " << a.channels
                      << " channels / " << imported.source.encoding.label() << std::endl;
            check(a.frames() > 0 && imported.source.encryptedFormat == "NCM",
                  "upstream NCM real file imports through separate process");
            fs::copy_file(imported.source.importFiles->decodedPath,
                          root / ("real-ncm." + imported.source.encoding.extension()),
                          fs::copy_options::overwrite_existing);
            writeAudio(a, root / "real-ncm-copy.wav", Encoding::pcm(a.rate, a.channels));
            check(readAudio(root / "real-ncm-copy.wav").frames() == a.frames(),
                  "upstream NCM save and readback");
        }
        if (fs::exists(root / "tone.ogg")) {
            auto ogg = read(root / "tone.ogg"), b = ogg;
            unlock::staticDecrypt(b, 0);
            write(root / "tone.mgg", b);
            {
                auto imported = load(root / "tone.mgg");
                check(imported.audio.frames() == 144000 && imported.audio.channels == 2 &&
                          imported.audio.rate == 48000 &&
                          read(imported.source.importFiles->decodedPath) == ogg,
                      "MGG Vorbis preserves payload and exact decoded duration");
                check(!writableEncoding(imported.source.encoding),
                      "Vorbis import defaults to writable copy format");
            }
            b[40] ^= 1;
            write(root / "damaged.mgg", b);
            fails(root / "damaged.mgg", "文件损坏");
        }
        check(fs::is_empty(imports), "all completed source lifetimes cleaned");
        std::cout << "IMPORT CHECKS PASSED: " << count << std::endl;
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL after " << count << ": " << e.what() << std::endl;
        return 1;
    }
}
