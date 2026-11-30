#include "EncryptedAudio.hpp"
#include <fstream>
#include <iostream>

namespace sk {
int importWorkerMain(int argc, const char **argv) {
    if (argc != 3) {
        std::cerr << "E 导入子进程参数无效。\n";
        return 2;
    }
    int last = -1;
    auto progress = [&](double value) {
        int p = std::clamp(int(value * 100), 0, 100);
        if (p != last) {
            last = p;
            std::cout << "P " << p << '\n' << std::flush;
        }
    };
    try {
        std::filesystem::path directory = argv[2];
        auto payload = decodeMusicFile(argv[1], directory, [&](double p) { progress(p * .55); });
        Document d =
            readAudio(payload.path, [&](double p) { progress(.55 + p * .4); }, maxImportPCMBytes);
        Encoding encoding = Encoding::inspect(payload.path);
        if (d.rate != encoding.format.mSampleRate ||
            d.channels != int(encoding.format.mChannelsPerFrame))
            throw std::runtime_error("文件损坏：内部音频格式与解码结果不符。");
        ImportHeader header;
        header.format = encoding.format;
        header.container = encoding.container;
        header.bits = encoding.bits;
        header.bitRate = encoding.bitRate;
        header.variableMP3 = encoding.variableMP3;
        header.wrapperLength = uint32_t(payload.wrapper.size());
        auto extension = payload.path.extension().string();
        header.extensionLength = uint32_t(extension.size());
        header.frames = d.frames();
        std::ofstream out(directory / "audio.pcm", std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char *>(&header), sizeof(header));
        out.write(payload.wrapper.data(), payload.wrapper.size());
        out.write(extension.data(), extension.size());
        for (Frame at = 0; at < d.frames();) {
            Frame end = std::min(d.frames(), at + 16384);
            auto block = d.samples({at, end});
            if (!std::all_of(block.begin(), block.end(), [](float v) { return std::isfinite(v); }))
                throw std::runtime_error("文件损坏：解码音频包含无效样本。");
            out.write(reinterpret_cast<const char *>(block.data()), block.size() * sizeof(float));
            if (!out)
                throw std::runtime_error("导入缓存写入失败，请检查可用磁盘空间。");
            at = end;
            progress(.95 + .04 * double(at) / d.frames());
        }
        out.close();
        if (!out)
            throw std::runtime_error("导入缓存写入失败。");
        progress(1);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "E " << e.what() << '\n' << std::flush;
        return 1;
    }
}
} // namespace sk
#ifndef SK_IMPORT_NO_MAIN
int main(int argc, const char **argv) {
    return sk::importWorkerMain(argc, argv);
}
#endif
