#pragma once
#include "BranchGraph.hpp"
#include <atomic>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <new>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace sk {
// Private to one open editor. Only the editor writes parameter values. Preview
// workers read them directly, independent of the application's UI and disk I/O.
class PluginEditorLink {
    struct Control {
        std::atomic<uint64_t> bits, changedAt, hostValue;
        uint32_t id;
    };
    // The GUI analyzer receives a bounded copy of the live insert input. A busy
    // vendor window may skip old meter blocks, but can never stall the audio.
    static constexpr uint64_t tapCapacity = 64;
    struct TapBlock {
        std::atomic<uint64_t> tag{0}, frame{0}, size{0};
        std::atomic<uint64_t> samples[128]{};
    };
    struct Header {
        std::atomic<uint64_t> revision, raise, snapshot, completed, space, pause, opaque;
        std::atomic<int> editorPID{0}, writerPID{0}, slot{0};
        std::atomic<double> x{0}, y{0}, width{0}, height{0};
        std::atomic<bool> audition{false}, hiddenForRender{false};
        std::atomic<uint64_t> nextBlock{0};
        TapBlock tap[tapCapacity];
        uint32_t count;
    };
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    void *map = MAP_FAILED;
    size_t bytes = 0;
    bool owner = false;
    Header &header() const { return *static_cast<Header *>(map); }
    Control *controls() const { return reinterpret_cast<Control *>(static_cast<Header *>(map) + 1); }
    static uint64_t bits(double v) {
        uint64_t b;
        std::memcpy(&b, &v, sizeof(b));
        return b;
    }
    static double value(uint64_t b) {
        double v;
        std::memcpy(&v, &b, sizeof(v));
        return v;
    }
    void openFile(bool create, size_t count) {
        std::string file = path + "/controls";
        int fd = ::open(file.c_str(), create ? O_RDWR | O_CREAT | O_EXCL : O_RDWR, 0600);
        if (fd < 0)
            throw std::runtime_error("无法连接插件编辑窗口。");
        struct stat st{};
        if (create)
            bytes = sizeof(Header) + count * sizeof(Control);
        bool ok = create ? ftruncate(fd, bytes) == 0 : fstat(fd, &st) == 0;
        if (!create)
            bytes = st.st_size;
        if (ok && bytes >= sizeof(Header) && bytes <= sizeof(Header) + 100000 * sizeof(Control))
            map = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (map == MAP_FAILED)
            throw std::runtime_error("无法准备插件实时参数。");
        if (!create && bytes != sizeof(Header) + sizeof(Control) * header().count) {
            munmap(map, bytes);
            throw std::runtime_error("插件实时参数不完整。");
        }
    }

  public:
    std::string path;
    // Used by the host only, never persisted in a preset.
    std::atomic<bool> cancelled{false};
    explicit PluginEditorLink(const std::vector<EffectParameter> &params) : owner(true) {
        if (params.size() > 100000)
            throw std::runtime_error("插件参数过多。");
        auto pattern = (std::filesystem::temp_directory_path() / "shengke-editor-XXXXXX").string();
        if (!mkdtemp(pattern.data()))
            throw std::runtime_error("无法创建插件编辑缓存。");
        path = pattern;
        try {
            openFile(true, params.size());
        } catch (...) {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
            throw;
        }
        new (map) Header{};
        header().count = uint32_t(params.size());
        for (size_t i = 0; i < params.size(); ++i) {
            auto *p = new (controls() + i) Control{};
            p->id = params[i].id;
            p->bits.store(bits(NAN));
            p->hostValue.store(bits(NAN));
        }
    }
    explicit PluginEditorLink(const std::string &directory) : path(directory) { openFile(false, 0); }
    PluginEditorLink(const PluginEditorLink &) = delete;
    ~PluginEditorLink() {
        if (map != MAP_FAILED)
            munmap(map, bytes);
        discard();
    }
    void discard() {
        if (!owner || cancelled.exchange(true))
            return;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    auto &commands() const { return header(); }
    void sendTap(const float *samples, int frames, int channels, int64_t at) const {
        auto &h = header();
        if (!h.audition.load() || h.writerPID.load() != getpid())
            return;
        auto seq = h.nextBlock.fetch_add(1);
        auto &block = h.tap[seq % tapCapacity];
        block.tag.store(seq * 2 + 1);
        block.frame.store(at, std::memory_order_relaxed);
        block.size.store(frames, std::memory_order_relaxed);
        for (int f = 0; f < frames; ++f) {
            uint64_t packed = 0;
            std::memcpy(&packed, samples + f * channels, channels * sizeof(float));
            block.samples[f].store(packed, std::memory_order_relaxed);
        }
        block.tag.store(seq * 2 + 2);
    }
    template <class Render> void consumeTap(uint64_t &cursor, int channels, Render render) const {
        auto &h = header();
        uint64_t end = h.nextBlock.load();
        if (!h.audition.load()) {
            cursor = end;
            return;
        }
        if (end - cursor > tapCapacity)
            cursor = end - tapCapacity;
        float samples[256];
        for (; cursor < end; ++cursor) {
            auto &block = h.tap[cursor % tapCapacity];
            auto tag = block.tag.load();
            if (tag == cursor * 2 + 1 || tag < cursor * 2 + 2)
                break;
            if (tag != cursor * 2 + 2)
                continue;
            int count = int(block.size.load());
            int64_t pos = block.frame.load();
            if (count < 1 || count > 128)
                continue;
            for (int f = 0; f < count; ++f) {
                auto packed = block.samples[f].load(std::memory_order_relaxed);
                std::memcpy(samples + f * channels, &packed, channels * sizeof(float));
            }
            if (block.tag.load() == tag)
                render(samples, count, pos);
        }
    }
    void setFromHost(size_t index, double v) {
        if (index < header().count && std::isfinite(v))
            controls()[index].hostValue.store(bits(v));
    }
    template <class Apply> void receiveFromHost(std::vector<double> &last, Apply apply) {
        for (size_t i = 0; i < header().count; ++i) {
            auto &p = controls()[i];
            if (!std::isfinite(value(p.hostValue.load())))
                continue;
            double v = value(p.hostValue.exchange(bits(NAN)));
            apply(p.id, v);
            last[i] = NAN; // Re-publish the value the plugin actually accepted.
        }
    }
    // Called on the editor's UI loop with values in the original parameter order.
    void publish(const std::vector<EffectParameter> &params, std::vector<double> &last) {
        if (params.size() != header().count || params.size() != last.size())
            return;
        bool changed = false;
        for (size_t i = 0; i < params.size(); ++i) {
            double v = params[i].curve.value;
            if (!std::isfinite(v) || last[i] == v || controls()[i].id != params[i].id)
                continue;
            if (!changed) {
                header().revision.fetch_add(1);
                changed = true;
            }
            controls()[i].bits.store(bits(v), std::memory_order_relaxed);
            controls()[i].changedAt.store(header().revision.load() + 1);
            last[i] = v;
        }
        if (changed)
            header().revision.fetch_add(1);
    }
    template <class Changed>
    bool update(std::vector<EffectParameter> &params, uint64_t &seen, Changed changed) const {
        uint64_t rev = header().revision.load();
        if (rev == seen || (rev & 1))
            return false;
        for (size_t i = 0; i < params.size() && i < header().count; ++i) {
            double v = value(controls()[i].bits.load(std::memory_order_relaxed));
            const auto &control = controls()[i];
            if (control.changedAt.load() <= seen || control.id != params[i].id || !std::isfinite(v) ||
                params[i].curve.value == v || std::isfinite(value(control.hostValue.load())))
                continue;
            params[i].curve.value = v;
            changed(params[i]);
        }
        seen = rev;
        return true;
    }
    bool update(std::vector<EffectParameter> &params, uint64_t &seen) const {
        return update(params, seen, [](const EffectParameter &) {});
    }
};
} // namespace sk
