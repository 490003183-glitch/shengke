#pragma once
#include "PluginHost.hpp"
#include "PluginEditorLink.hpp"
#include "BranchJSON.hpp"
#include "PreviewSocket.hpp"

namespace sk {
// Each insert pulls aligned input from its predecessor. Only its current
// 128-frame slice survives the call; latency tails are flushed with zero input.
class PreviewInsert {
    std::unique_ptr<HostedProcessor> processor;
    std::vector<EffectParameter> parameters;
    std::function<void(float *, int)> upstream;
    std::unique_ptr<PluginEditorLink> editor;
    uint64_t revision = 0;
    int channels, latency, skip, available = 0, index = 0;
    int64_t position, end;
    float input[256], output[256];
  public:
    PreviewInsert(const HostedEffect &fx, double rate, int channels, int64_t start, int64_t end,
                  std::function<void(float *, int)> upstream)
        : processor(createHostedProcessor(fx, rate, channels)), parameters(fx.parameters),
          upstream(std::move(upstream)), channels(channels), latency(processor->latency()),
          skip(latency), position(start), end(end) {
        if (!fx.editorLink.empty()) {
            try {
                editor = std::make_unique<PluginEditorLink>(fx.editorLink);
                editor->commands().writerPID.store(getpid());
            } catch (const std::exception &) {
                // A removed editor can outlive a queued preview request.
                if (std::filesystem::exists(fx.editorLink)) throw;
            }
        }
        if (latency < 0 || latency > 30 * rate) throw std::runtime_error("插件报告的延迟无效。");
    }
    void read(float *destination, int count) {
        while (count) {
            if (!available) {
                int frames = int(std::min<int64_t>(128, end + latency - position));
                if (frames <= 0) throw std::runtime_error("试听插件尾部不完整。");
                int sourceFrames = int(std::clamp<int64_t>(end - position, 0, frames));
                if (sourceFrames) upstream(input, sourceFrames);
                std::fill(input + sourceFrames * channels, input + frames * channels, 0.f);
                if (editor) {
                    editor->update(parameters, revision, [&](const EffectParameter &p) {
                        if (p.curve.points.empty()) processor->parameterChanged(p);
                    });
                    editor->sendTap(input,frames,channels,position);
                }
                processor->process(input, output, frames, position, parameters);
                if (processor->latency() != latency) throw std::runtime_error("插件延迟已改变，请重新开始试听。");
                for (int i = 0; i < frames * channels; ++i)
                    if (!std::isfinite(output[i])) throw std::runtime_error("插件输出无效。");
                position += frames;
                index = std::min(skip, frames);
                skip -= index;
                available = frames - index;
            }
            int n = std::min(available, count);
            std::copy_n(output + index * channels, n * channels, destination);
            destination += n * channels;
            count -= n;
            available -= n;
            index += n;
        }
    }
};

inline void streamPreview(NSDictionary *request, double rate, int channels) {
    const int fd = STDIN_FILENO;
    int64_t start = [request[@"start"] longLongValue], end = [request[@"frames"] longLongValue];
    if (start < 0 || end <= start) throw std::runtime_error("试听区间无效。");
    std::vector<float> input(previewPacketFrames * channels), output(input.size());
    int64_t sourceCursor = start;
    int packet = [request[@"packet"] intValue] == 512 ? 512 : previewPacketFrames;
    int cursor = 0, buffered = 0;
    std::function<void(float *, int)> read = [&](float *dest, int n) {
        while (n) {
            if (cursor == buffered) {
                buffered = int(std::min<int64_t>(packet, end - sourceCursor));
                if (!buffered) throw std::runtime_error("试听源音频提前结束。");
                PreviewPacket msg{PreviewMessage::input, buffered};
                previewTransfer(fd, &msg, sizeof msg, true);
                previewTransfer(fd, input.data(), buffered * channels * sizeof(float), false);
                sourceCursor += buffered;
                cursor = 0;
            }
            int take = std::min(n, buffered - cursor);
            std::copy_n(input.data() + cursor * channels, take * channels, dest);
            dest += take * channels;
            n -= take;
            cursor += take;
        }
    };
    std::vector<std::unique_ptr<PreviewInsert>> chain;
    for (NSDictionary *d in request[@"effects"]) {
        auto fx = effectFromJSON(d);
        fx.editorLink = branchText(d[@"editorLink"]);
        if (fx.bypass) continue;
        auto &node = chain.emplace_back(std::make_unique<PreviewInsert>(fx, rate, channels, start, end, std::move(read)));
        read = [stage = node.get()](float *dest, int count) { stage->read(dest, count); };
    }
    for (int64_t at = start; at < end;) {
        @autoreleasepool {
            int n = int(std::min<int64_t>(packet, end - at));
            read(output.data(), n);
            PreviewPacket msg{PreviewMessage::output, n};
            previewTransfer(fd, &msg, sizeof msg, true);
            previewTransfer(fd, output.data(), n * channels * sizeof(float), true);
            at += n;
        }
    }
}
} // namespace sk
