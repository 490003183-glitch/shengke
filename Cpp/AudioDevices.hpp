#pragma once
#include "Core.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>

namespace sk {
struct AudioDevice {
    AudioDeviceID id = 0;
    std::string uid, name;
    int inputs = 0, outputs = 0;
};
struct AudioRoute {
    std::string uid;         // Empty follows the system default; never changes that default.
    int channels = 0;        // 0: automatic mono/stereo, otherwise 1 or 2.
    int left = 0, right = 1; // Physical channels, zero based.
};
struct ResolvedRoute {
    AudioDevice device;
    int channels;
    std::vector<SInt32> map;
};
std::vector<AudioDevice> audioDevices();
AudioDeviceID defaultDevice(bool input);
ResolvedRoute resolveRoute(const AudioRoute &, bool input);
ResolvedRoute resolveRoute(const AudioRoute &, bool input, const std::vector<AudioDevice> &,
                           AudioDeviceID defaultID);
void audioCheck(OSStatus status, const char *operation);
void setOutputDevice(AudioUnit, const ResolvedRoute &);
void setOutputChannels(AudioUnit, const ResolvedRoute &);
bool deviceAvailable(AudioDeviceID);
Document matchRecordingChannels(const Document &, int channels);

// An input queue performs hardware rate conversion; explicit channel assignments select
// physical inputs before data reaches the float WAV writer. No global device preferences.
class InputRecorder {
    AudioQueueRef queue_ = nullptr;
    ExtAudioFileRef file_ = nullptr;
    CFStringRef uid_ = nullptr;
    std::atomic<bool> stopping_{false};
    std::atomic<OSStatus> error_{0};
    std::atomic<Frame> frames_{0};
    std::atomic<float> peaks_[2]{};
    double rate_;
    int channels_;
    AudioDeviceID device_;
    static void receive(void *, AudioQueueRef, AudioQueueBufferRef, const AudioTimeStamp *, UInt32,
                        const AudioStreamPacketDescription *);
    void close() noexcept;

  public:
    InputRecorder(const std::filesystem::path &, double rate, const ResolvedRoute &);
    ~InputRecorder();
    InputRecorder(const InputRecorder &) = delete;
    void start();
    void finish();
    int channels() const {
        return channels_;
    }
    double seconds() const {
        return frames_.load() / rate_;
    }
    float peak(int c) {
        return peaks_[std::min(c, channels_ - 1)].exchange(0);
    }
    OSStatus error() const {
        return error_.load();
    }
    AudioDeviceID device() const {
        return device_;
    }
};
} // namespace sk
