#pragma once
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <functional>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>

namespace sk {
// Only the two ends of a local socketpair see these messages. Plugin stdout is separate.
enum class PreviewMessage : int32_t { input, output };
struct PreviewPacket { PreviewMessage kind; int32_t frames; };
constexpr int previewPacketFrames = 2048;

inline void previewTransfer(int fd, void *bytes, size_t size, bool sendData,
                            const std::function<bool()> &cancelled = {}) {
    auto p = static_cast<char *>(bytes);
    auto last = std::chrono::steady_clock::now();
    while (size) {
        if (cancelled && cancelled()) throw std::runtime_error("试听已取消。");
        pollfd descriptor{fd, short(sendData ? POLLOUT : POLLIN), 0};
        int ready = poll(&descriptor, 1, cancelled ? 25 : -1);
        if (ready < 0 && errno == EINTR) continue;
        if (!ready) {
            if (std::chrono::steady_clock::now() - last > std::chrono::seconds(20))
                throw std::runtime_error("试听插件未响应。");
            continue;
        }
        if (ready < 0) throw std::runtime_error("试听插件连接失败。");
        auto n = sendData ? send(fd, p, size, MSG_DONTWAIT) : recv(fd, p, size, MSG_DONTWAIT);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (n <= 0) throw std::runtime_error("试听插件连接已关闭。");
        p += n;
        size -= n;
        last = std::chrono::steady_clock::now();
    }
}
} // namespace sk
